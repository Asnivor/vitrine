// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0 src/mame/fujitsu/fm7.cpp and fm7.h (memory maps, interrupts and I/O)
// Derived from: MAME @ db241df3f0 src/mame/fujitsu/fm7_v.cpp (display CPU handshake and monitor switching)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fm7/fm7.h"

#include "common/hash.h"
#include "cores/fm7/keyboard.h"
#include "cores/fm7/video.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/ymopn/ymopn.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/imd/imd.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/t77/t77.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

using fm7::Video;
// MAME fm7 and fm77av use 16.128 MHz / 8 for E and 4.9152 MHz / 4
// for the AY or YM. Both models use a 1024 by 262 dot raster.
constexpr int kClock = 2'016'000, kSoundClock = 1'228'800;
constexpr int kLineCycles = Video::kDots / 8;
constexpr int kFrameCycles = kLineCycles * Video::kLines;
constexpr int kKeyIrq = 1, kTimerIrq = 4, kFmIrq = 8;
constexpr int kHalt = 0x80, kCancel = 0x40, kMotor = 2, kOutput = 1;
constexpr int kSpeaker = 1, kTimed = 0x40, kContinuous = 0x80;
constexpr int kMapEnable = 0x80, kWindowEnable = 0x40, kBootWrite = 1;
constexpr int kDiskMotor = 0x80, kDrq = 0x80, kIntrq = 0x40;
constexpr int kNmiMask = 0x80, kNarrow = 0x40, kInitDisable = 2;
constexpr int kBeepCycles = kClock * 205 / 1000;
constexpr int kTimerNs = 2'034'500;
constexpr int kSubPeriod = kClock / 50;
constexpr int kBank = 4096, kWindow = 0x7C00, kInit = 0x6000, kBasic = 0x8000, kFixed = 0xFC00;
constexpr int kShared = 0xFC80, kBoot = 0xFE00, kBootEnd = 0xFFE0, kVectors = 0xFFF0;
constexpr int kSubShared = 0xD380, kFont = 0xD800, kMonitor = 0xE000;
enum MainPort {
  kKeys = 0xFD00,
  kKeyData,
  kMask,
  kCause,
  kAttention,
  kInterface,
  kBootMode = 0xFD0B,
  kPsg = 0xFD0D,
  kPsgData,
  kBasicSwitch,
  kInitSwitch,
  kMode = 0xFD12,
  kSubBank,
  kOpn = 0xFD15,
  kOpnData,
  kFmStatus,
  kStatus,
  kTrack,
  kSector,
  kData,
  kSide,
  kDrive,
  kDensity,
  kRequests,
  kKanjiHigh,
  kKanjiLow,
  kKanjiLeft,
  kKanjiRight,
  kAnalogue = 0xFD30,
  kPlanes = 0xFD37,
  kPalette,
  kMmr = 0xFD80,
  kSegment = 0xFD90,
  kWindowOffset = 0xFD92,
  kMapping
};
enum SubPort {
  kSubKeys = 0xD400,
  kSubData,
  kCancelAck,
  kBuzzer,
  kRequestAttention,
  kCrt = 0xD408,
  kAccess,
  kBusy,
  kScrollHigh = 0xD40E,
  kScrollLow,
  kAlu,
  kFlags = 0xD430,
  kEncoder,
  kEncoderStatus
};

class Fm7;
struct Link {
  Fm7& machine_;
  bool sub_;
  int cycles_ = 0;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<Link>;

// Each link counts E cycles in the current 6809 instruction. Dispatch the
// next instruction when its time comes, carrying any overrun across rasters.
class Fm7 final : public Core,
                  private MediaBay,
                  private DriveLight,
                  private DriveActivity,
                  private DiskInfo,
                  private TapeDeckStatus,
                  private MemoryDomains,
                  private OnScreenKeyboard,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks {
  friend struct Link;

public:
  explicit Fm7(const CoreCreateParams& params)
      : av_(params.sync_settings.get_string("model") == "fm77av"),
        slow_(params.sync_settings.get_string("model") == "fm8"),
        dos_(params.sync_settings.get_string("boot") == "dos"), keyboard_(controller_, av_),
        deck_(tape_link_, kClock / 3'500'000.0) {
    const auto load = [&](const char* id, std::span<std::uint8_t> target, bool optional = false) {
      const auto data = params.firmware ? params.firmware(std::string("fm7.") + id) : std::nullopt;
      if (data && data->size() == target.size()) {
        std::copy(data->begin(), data->end(), target.begin());
      } else if (!optional) {
        throw std::runtime_error(std::string("Missing Fujitsu firmware for ") + id);
      }
    };
    const bool newer = params.sync_settings.get_string("model") == "fmnew7";
    load(slow_ ? "basic10" : newer || av_ ? "basic302" : "basic300", basic_);
    load(slow_ ? "sub8" : "subsys_c", monitor_);
    kanji_.fill(255);
    load("kanji", kanji_, true);
    if (av_) {
      load("initiate", initiate_);
      load("subsys_a", type_a_);
      load("subsys_b", type_b_);
      load("subsyscg", font_);
      sound_.emplace();
    } else if (slow_) {
      load(dos_ ? "dos8" : "bas8", boot_);
    } else {
      load(!dos_ ? "boot_bas" : newer ? "new_dos" : "boot_dos", boot_);
    }
    main_bus_.machine_ = sub_bus_.machine_ = tape_link_.machine_ = this;
    sub_bus_.sub_ = true;
    fdc_.set_1793(true);
    fdc_.set_drive_ready(true);
    fdc_.set_type1_commit_us(32);
    fdc_.set_external_motor(true);
    fdc_.drives = {&drives_[0], &drives_[1]};
    fdc_.configure_timing(kClock);
    synth_.set_rates(av_ ? kSoundClock : kClock, kAudioSampleRate);
    beeper_.set_volume(30);
    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kSoundClock, kClock);
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {"fm7"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> keys;
    if (keyboard_.caps_led()) {
      keys.emplace_back("Key CAPS");
    }
    if (keyboard_.kana_led()) {
      keys.emplace_back("Key KANA");
    }
    return keys;
  }
  Rational refresh_rate() const override { return {kClock, kFrameCycles}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override { return video_.view(); }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if ((power && !power_held_) || (restart && !reset_held_)) {
      reset(power);
    }
    power_held_ = power;
    reset_held_ = restart;
    const bool breaking = keyboard_.breaking();
    const int key = keyboard_.sample(input);
    if (keyboard_.breaking() && !breaking) {
      main_.firq = true;
    }
    if (key != 0) {
      key_ = key;
      if ((mask_ & kKeyIrq) != 0) {
        pending_ |= kKeyIrq;
      } else {
        sub_.firq = true;
      }
    }
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && tape_held_[index] == 0) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    if (sound_) {
      sound_->inputs(keyboard_.stick(0), keyboard_.stick(1));
    }
    polled_ = false;
    for (int line = 0; line < Video::kLines; ++line) {
      blank_ = line < Video::kTop || line >= Video::kTop + Video::kHeight;
      sync_ = line < 8; // MAME av_vsync, about 510 microseconds
      for (int tick = 0; tick < kLineCycles; ++tick) {
        clock();
      }
      flush_fdc();
      if (sound_) {
        flush_sound();
      }
      if (motor_ && deck_.playing()) {
        (void)deck_.ear_bit(now());
      }
      video_.raster(line, flags.render_video);
    }
    if (sound_) {
      sound_->end_frame();
      sound_event_ = sound_->next_event();
    } else {
      psg_.end_frame(synth_, kFrameCycles);
    }
    audio_ = synth_.end_frame(sound_cycle_);
    sound_cycle_ = 0;
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, kFrameCycles};
  }

private:
  std::int64_t now() const { return ticks_; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      extended_.fill(0);
      work_.fill(0);
      video_.ram_.fill(0);
      std::fill_n(work_.begin() + (kSubShared - Video::kPage), 128, std::uint8_t{255});
      main_.power_on();
      sub_.power_on();
    } else {
      main_.reset();
      sub_.reset();
    }
    main_link_.cycles_ = sub_link_.cycles_ = 0;
    video_.reset();
    keyboard_.reset_encoder();
    busy_ = true;
    attention_ = sub_reset_ = false;
    mask_ = pending_ = key_ = sub_bank_ = segment_ = window_ = 0;
    mode_ = 0;
    init_enabled_ = av_;
    basic_enabled_ = av_ || !dos_;
    if (av_) {
      std::copy_n(initiate_.end() - 16, 16, ram_.begin() + kVectors);
    } else {
      // MAME machine_start supplies the reset vector outside the boot ROM.
      ram_[Cpu::kVecReset] = kBoot >> 8;
      ram_[Cpu::kVecReset + 1] = 0;
    }
    deck_.stop(false);
    motor_ = false;
    fdc_.reset();
    for (auto& drive : drives_) {
      drive.motor_on = false;
    }
    side_ = drive_ = 0;
    psg_.reset();
    if (sound_) {
      sound_->reset();
      sound_event_ = sound_->next_event();
    }
    speaker_ = beep_ = 0;
    latch_ = 0;
    kanji_address_ = 0;
    if (power) {
      banks_.fill(0);
    }
    timer_ = sub_timer_ = 0;
  }

  void clock() {
    // MAME timer_irq uses a 2034500 ns period. Carry the fraction of
    // an E clock, independently of the 20 ms cursor interrupt.
    timer_ += 1'000'000;
    constexpr auto kPeriod = static_cast<std::int64_t>(kTimerNs) * (kClock / 1000);
    if (timer_ >= kPeriod) {
      timer_ -= kPeriod;
      pending_ |= mask_ & kTimerIrq;
    }
    if (++sub_timer_ == kSubPeriod) {
      sub_timer_ = 0;
      if (!sub_.halt && (video_.flags_ & kNmiMask) == 0) {
        sub_.nmi = true;
      }
    }
    if (video_.busy_ > 0) {
      --video_.busy_;
    }
    if (beep_ > 0) {
      --beep_;
    }
    if (++tone_ == kClock / 2400) {
      tone_ = 0;
      phase_ = !phase_;
      speaker();
    }
    ++fdc_pending_;
    if (!reset_held_) {
      // FM-8 divides its 4.9152 MHz crystal by four. The sub CPU
      // still takes all 128 E cycles per line (MAME fm8 configuration).
      main_fraction_ += slow_ ? kSoundClock : kClock;
      if (main_fraction_ >= kClock) {
        main_fraction_ -= kClock;
        while (main_link_.cycles_ == 0) {
          main_.irq = pending_ != 0;
          main_.step();
        }
        --main_link_.cycles_;
      }
      while (sub_link_.cycles_ == 0) {
        sub_.step();
      }
      --sub_link_.cycles_;
    }
    ++ticks_;
    if (av_) {
      sound_fraction_ += kSoundClock;
      if (sound_fraction_ >= kClock) {
        sound_fraction_ -= kClock;
        ++sound_cycle_;
        if (sound_cycle_ >= sound_event_) {
          flush_sound();
        }
      }
    } else {
      ++sound_cycle_;
    }
  }

  void speaker() {
    const bool on = (speaker_ & kSpeaker) != 0 && (beep_ > 0 || (speaker_ & kContinuous) != 0);
    beeper_.set_level(synth_, sound_cycle_, on && phase_);
  }

  void flush_sound() {
    sound_->run_to(sound_cycle_, synth_);
    sound_event_ = sound_->next_event();
    pending_ = (pending_ & ~kFmIrq) | (sound_->interrupt() ? kFmIrq : 0);
  }

  void sound_command(int command) {
    enum Function { kRead = 1, kWrite, kSelect, kReadStatus, kJoystick = 9 };
    if (sound_) {
      flush_sound();
      if (command == kRead || command == kReadStatus) {
        latch_ = sound_->read(command == kRead ? 1 : 0);
      } else if (command == kWrite || command == kSelect) {
        sound_->write(command == kWrite ? 1 : 0, latch_);
        flush_sound();
      } else if (command == kJoystick) {
        polled_ = true;
        latch_ = keyboard_.stick(0);
      }
    } else if (command == kSelect) {
      psg_.select_register(latch_ & 15);
    } else if (command == kWrite) {
      psg_.update(synth_, sound_cycle_);
      psg_.write(latch_);
    } else if (command == kRead) {
      latch_ = static_cast<std::uint8_t>(psg_.read());
    }
  }

  int physical(int address) const {
    if (!av_ || address >= kFixed) {
      return 0x30000 + address;
    }
    if ((mode_ & kWindowEnable) != 0 && address >= kWindow && address < kBasic) {
      return (address + window_ * 256) & 65535;
    }
    if ((mode_ & kMapEnable) != 0) {
      return banks_[segment_ * 16 + address / kBank] * kBank + address % kBank;
    }
    return 0x30000 + address;
  }

  std::uint8_t read(int address, bool effects) {
    // FD05 HALT gives the host the 128-byte command buffer at D380.
    if (address >= kShared && address < kKeys) {
      return sub_.halt ? work_[kSubShared - Video::kPage + address - kShared] : 255;
    }
    if (address >= kKeys && address < kBoot) {
      return input(address, effects);
    }
    if (!av_ && address >= kBoot && address < kBootEnd) {
      return boot_[address - kBoot];
    }
    if (init_enabled_ && address >= kVectors) {
      return initiate_[address - kVectors + initiate_.size() - 16];
    }
    const int mapped = physical(address);
    address = mapped & 65535;
    switch (mapped >> 16) {
    case 0:
      return extended_[address];
    case 1:
      return sub_read(address, effects);
    case 2:
      return extended_[65536 + address];
    case 3:
      if (init_enabled_ && address >= kInit && address < kBasic) {
        return initiate_[address - kInit];
      }
      if (basic_enabled_ && address >= kBasic && address < kFixed) {
        return basic_[address - kBasic];
      }
      return ram_[address];
    default:
      return 255;
    }
  }

  void write(int address, std::uint8_t value) {
    if (address >= kShared && address < kKeys) {
      if (sub_.halt) {
        work_[kSubShared - Video::kPage + address - kShared] = value;
      }
      return;
    }
    if (address >= kKeys && address < kBoot) {
      output(address, value);
      return;
    }
    if (address >= kBoot && address < kBootEnd && (mode_ & kBootWrite) == 0) {
      return; // AV boot RAM write enable
    }
    const int mapped = physical(address);
    address = mapped & 65535;
    switch (mapped >> 16) {
    case 0:
      extended_[address] = value;
      break;
    case 1:
      sub_write(address, value);
      break;
    case 2:
      extended_[65536 + address] = value;
      break;
    case 3:
      ram_[address] = value;
      break;
    }
  }

  std::uint8_t input(int port, bool effects) {
    if (effects && port >= kStatus && port <= kRequests) {
      flush_fdc();
    }
    if (port >= kPalette && port < kPalette + 8) {
      return video_.pens_[port - kPalette];
    }
    if (av_ && port >= kMmr && port < kSegment) {
      return banks_[segment_ * 16 + port - kMmr];
    }
    switch (port) {
    case kKeys:
    case kSubKeys:
      polled_ |= effects;
      return static_cast<std::uint8_t>(((key_ >> 1) & 128) | (port == kKeys && !slow_ ? 1 : 0));
    case kKeyData:
    case kSubData:
      if (effects) {
        polled_ = true;
        pending_ &= ~kKeyIrq;
      }
      return static_cast<std::uint8_t>(key_);
    case kMask:
      // The cassette input floats high with the motor off. No printer attached.
      return !motor_ || !deck_.playing() || (effects ? deck_.ear_bit(now()) : deck_.ear_level()) ? 0xF0 : 0x70;
    case kCause: {
      const auto flags = static_cast<std::uint8_t>(~pending_);
      if (effects) {
        pending_ &= ~kTimerIrq;
      }
      return flags;
    }
    case kAttention: {
      const auto flags = static_cast<std::uint8_t>(255 - (attention_ ? 1 : 0) - (keyboard_.breaking() ? 2 : 0));
      if (effects) {
        attention_ = false;
        polled_ = true;
      }
      return flags;
    }
    case kInterface:
      return busy_ || sub_.halt ? 0xFE : 0x7E;
    case kBootMode:
      return av_ && !dos_ ? 0xFE : 255;
    case kBasicSwitch:
      if (effects) {
        basic_enabled_ = true;
      }
      return 0;
    case kMode:
      return av_ ? 0xBC | (video_.analogue_ ? kNarrow : 0) | (blank_ ? 0 : 2) | (sync_ ? 1 : 0) : 255;
    case kPsgData:
      return slow_ ? 255 : latch_;
    case kOpnData:
      return av_ ? latch_ : 255;
    case kFmStatus:
      return static_cast<std::uint8_t>(~(pending_ & kFmIrq));
    case kStatus:
      return effects ? fdc_.read(0) : 255;
    case kTrack:
      return effects ? fdc_.read(1) : fdc_.peek(1);
    case kSector:
      return effects ? fdc_.read(2) : fdc_.peek(2);
    case kData:
      return effects ? fdc_.read(3) : 255;
    case kSide:
      return side_ | 0xFE;
    case kDrive:
      return drive_;
    case kRequests:
      return (fdc_.intrq() ? kIntrq : 0) | (fdc_.drq() ? kDrq : 0);
    case kKanjiLeft:
    case kKanjiRight:
      return kanji_[kanji_address_ * 2 + port - kKanjiLeft];
    case kMapping:
      return av_ ? mode_ : 255;
    default:
      return 255;
    }
  }

  void output(int port, std::uint8_t value) {
    if (port >= kStatus && port <= kDrive) {
      flush_fdc();
    }
    if (port >= kPalette && port < kPalette + 8) {
      video_.pens_[port - kPalette] = value & 7;
    }
    switch (port) {
    case kKeys:
      if (motor_ != ((value & kMotor) != 0)) {
        motor_ = !motor_;
        if (!motor_) {
          deck_.stop(false);
        } else if (!deck_.recording() && deck_.loaded()) {
          deck_.play();
        }
      }
      if (motor_ && deck_.recording()) {
        deck_.record_level((value & kOutput) != 0, now());
      }
      break;
    case kMask:
      mask_ = value;
      break;
    case kCause:
      speaker_ = value;
      beep_ = (value & kTimed) != 0 ? kBeepCycles : 0;
      speaker();
      break;
    case kInterface:
      sub_.halt = (value & kHalt) != 0;
      busy_ |= sub_.halt;
      sub_.irq |= (value & kCancel) != 0;
      break;
    case kBasicSwitch:
      basic_enabled_ = false;
      break;
    case kPsg:
      if (!slow_) {
        sound_command(value & 3);
      }
      break;
    case kPsgData:
      latch_ = value;
      break;
    // MAME fdc_w and the split boot ROM at FF62 use the WD command
    // bytes directly. The external bus polarity is transparent here.
    case kStatus:
      fdc_.write(0, value);
      break;
    case kTrack:
      fdc_.write(1, value);
      break;
    case kSector:
      fdc_.write(2, value);
      break;
    case kData:
      fdc_.write(3, value);
      break;
    case kSide:
    case kDrive:
      if (port == kDrive) {
        drive_ = (value & 3) < 2 ? value : 0;
      } else {
        side_ = value & 1;
      }
      fdc_.select(drive_ & 1, side_, true);
      drives_[drive_ & 1].motor_on = (drive_ & kDiskMotor) != 0;
      break;
    case kKanjiHigh:
      kanji_address_ = (kanji_address_ & 255) | (value << 8);
      break;
    case kKanjiLow:
      kanji_address_ = (kanji_address_ & 0xFF00) | value;
      break;
    case kPlanes:
      video_.mask_ = value;
      break;
    }
    if (!av_) {
      return;
    }
    if (port >= kMmr && port < kSegment) {
      banks_[segment_ * 16 + port - kMmr] = value;
    } else if (port >= kAnalogue && port < kAnalogue + 5) {
      video_.palette(port - kAnalogue, value);
    }
    switch (port) {
    case kInitSwitch:
      init_enabled_ = (value & kInitDisable) == 0;
      break;
    case kMode:
      video_.analogue_ = (value & kNarrow) != 0;
      break;
    case kSubBank:
      if ((value & 3) != sub_bank_) {
        sub_bank_ = value & 3;
        sub_.reset();
        busy_ = sub_reset_ = true;
      }
      break;
    case kOpn:
      sound_command(value & 15);
      break;
    case kOpnData:
      latch_ = value;
      break;
    case kSegment:
      segment_ = value & 7;
      break;
    case kWindowOffset:
      window_ = value;
      break;
    case kMapping:
      mode_ = value;
      break;
    }
  }

  std::uint8_t sub_read(int address, bool effects) {
    if (address < Video::kPage) {
      return video_.read(address, effects);
    }
    if (address >= kFont) {
      if (!av_) {
        return monitor_[address - kFont];
      }
      if (address < kMonitor) {
        return font_[(video_.flags_ & 3) * 2048 + address - kFont];
      }
      if (sub_bank_ == 0) {
        return monitor_[address - kFont];
      }
      const auto& rom = sub_bank_ == 1 ? type_a_ : sub_bank_ == 2 ? type_b_ : font_;
      return rom[address - kMonitor];
    }
    if (address >= kSubKeys + 256 && !av_) {
      return 255;
    }
    if (address < kSubKeys || address >= kSubKeys + 256) {
      return work_[address - Video::kPage];
    }
    if (av_ && address >= kAlu && address < kAlu + 28) {
      return video_.alu_read(address - kAlu);
    }
    switch (address) {
    case kSubKeys:
    case kSubData:
      return input(address, effects);
    case kCancelAck:
      if (effects) {
        sub_.irq = false;
      }
      return 0;
    case kBuzzer:
      if (effects && (speaker_ & kSpeaker) != 0) {
        beep_ = kBeepCycles;
      }
      break;
    case kRequestAttention:
      if (effects) {
        main_.firq = attention_ = true;
      }
      break;
    case kCrt:
      if (effects) {
        video_.enabled_ = true;
      }
      break;
    case kBusy:
      if (effects && !sub_.halt) {
        busy_ = false;
      }
      return 0;
    case kEncoder:
      return av_ ? keyboard_.receive(effects) : 255;
    case kEncoderStatus:
      return av_ ? keyboard_.status(now()) : 255;
    case kFlags:
      if (av_) {
        return 0x6A | (blank_ ? 0 : 128) | (video_.busy_ > 0 ? 0 : 16) | (sync_ ? 4 : 0) | (sub_reset_ ? 1 : 0);
      }
      break;
    }
    return 255;
  }

  void sub_write(int address, std::uint8_t value) {
    if (address < Video::kPage) {
      video_.write(address, value);
    } else if (address < kSubKeys || (av_ && address >= kSubKeys + 256 && address < kFont)) {
      work_[address - Video::kPage] = value;
    } else if (address == kBusy) {
      busy_ = true;
    } else if (address == kCrt) {
      video_.enabled_ = false;
    } else if (address == kScrollHigh || address == kScrollLow) {
      video_.scroll(address == kScrollLow, value);
    } else if (av_ && address == kEncoder) {
      keyboard_.transmit(value, now());
    } else if (av_ && address == kFlags) {
      video_.flags_ = value;
    } else if (av_ && address >= kAlu && address < kAlu + 28) {
      video_.alu_write(address - kAlu, value);
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("fm7", 2, [&] {
      const bool current = archive.section_version() >= 2; // (1: another model of the disk controller)
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("extended", std::span(extended_));
      archive.sync_array("work", std::span(work_));
      archive.sync_array("banks", std::span(banks_));
      archive.sync("ticks", ticks_);
      archive.sync("main_fraction", main_fraction_);
      archive.sync("timer", timer_);
      archive.sync("sub_timer", sub_timer_);
      archive.sync("phase", phase_);
      archive.sync("tone", tone_);
      archive.sync("beep", beep_);
      archive.sync("speaker", speaker_);
      archive.sync("mask", mask_);
      archive.sync("pending", pending_);
      archive.sync("key", key_);
      archive.sync("sub_bank", sub_bank_);
      archive.sync("mode", mode_);
      archive.sync("window", window_);
      archive.sync("segment", segment_);
      archive.sync("init_enabled", init_enabled_);
      archive.sync("basic_enabled", basic_enabled_);
      archive.sync("busy", busy_);
      archive.sync("attention", attention_);
      archive.sync("sub_reset", sub_reset_);
      archive.sync("motor", motor_);
      archive.sync("side", side_);
      archive.sync("drive", drive_);
      archive.sync("latch", latch_);
      archive.sync("kanji_address", kanji_address_);
      archive.sync("sound_fraction", sound_fraction_);
      archive.sync("sound_cycle", sound_cycle_);
      archive.sync("interrupt_taken", interrupt_taken_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.section("main", 1, [&] { main_.sync_state(archive); });
      archive.section("sub", 1, [&] { sub_.sync_state(archive); });
      archive.sync("main_cycles", main_link_.cycles_);
      archive.sync("sub_cycles", sub_link_.cycles_);
      keyboard_.sync_state(archive);
      video_.sync_state(archive);
      beeper_.sync_state(archive);
      if (sound_) {
        sound_->sync_state(archive);
        sound_event_ = sound_->next_event();
      } else {
        psg_.sync_state(archive);
      }
      devices::sync_1793_state(fdc_, archive, current);
      if (archive.is_reading()) {
        fdc_pending_ = 0; // the debugger loads a state in the middle of a line
      }
      if (!current) {
        fdc_.select(drive_ & 1, side_, true);
      }
      for (auto& drive : drives_) {
        drive.sync_state(archive);
      }
      archive.sync_array("tape_held", std::span(tape_held_));
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "fm7/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      for (std::size_t d = 0; d < disks_.size(); ++d) {
        disks_[d].sync_state(archive, "fm7/disk" + std::to_string(d));
        if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
          load_drive(static_cast<int>(d));
        }
      }
      for (auto& queue : disks_) {
        for (auto& entry : queue.entries()) {
          entry.value->sync_writes(archive);
        }
      }
      synth_.sync_state(archive);
    });
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);

    default:
      return nullptr;
    }
  }

  struct TapeLink final : devices::TapeHost {
    Fm7* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (motor_ && !deck_.recording()) {
        deck_.play();
      }
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kTapeSlot = 0;
  [[nodiscard]] int disk_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (slot == disk_slot_[static_cast<std::size_t>(d)]) {
        return d;
      }
    }
    return -1;
  }
  void load_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    report_disk_[d] = nullptr;
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    drives_[d].disk = entry != nullptr ? entry->value : nullptr;
  }
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int drive = disk_of(slot); drive >= 0) {
      auto disk = std::make_shared<devices::FluxDisk>(devices::is_flux_image(image) ? devices::load_disk_image(image)
                                                      : devices::is_td0(image)      ? devices::flux_from_td0(image)
                                                      : devices::is_imd(image)      ? devices::flux_from_imd(image)
                                                                                    : devices::flux_from_d88(image));
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("No such media slot");
    }
    auto blocks =
        devices::is_csw(image) || devices::is_wav(image) ? devices::read_tape(image) : devices::read_t77(image);
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      disks_[static_cast<std::size_t>(drive)].set_current(index);
      load_drive(drive);
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (const int drive = disk_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      in_drive_[static_cast<std::size_t>(drive)] = queue.current();
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    return tapes_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    return tapes_.current();
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return false;
    }
    auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      const auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (index >= queue.entries().size()) {
        return std::nullopt;
      }
      const auto& entry = queue.entries()[index];
      if (!entry.value || !entry.value->has_writes()) {
        return std::nullopt;
      }
      return devices::write_disk_image(*entry.value, entry.name, "d88");
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  [[nodiscard]] bool floppy_active() const { return fdc_.busy() || drives_[0].motor_on || drives_[1].motor_on; }
  bool light_on() const override { return deck_.playing() || deck_.recording() || floppy_active(); }
  std::string light_label() const override { return floppy_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the 5.25" minifloppy drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (const auto& drive : drives_) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = drives_[static_cast<std::size_t>(drive & 1)];
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = drives_[d].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> result;
    const auto append = [&](const Cpu& cpu, const std::string& prefix) {
      result.push_back({prefix + "A", cpu.A, 8});
      result.push_back({prefix + "B", cpu.B, 8});
      result.push_back({prefix + "D", cpu.d(), 16});
      result.push_back({prefix + "X", cpu.X, 16});
      result.push_back({prefix + "Y", cpu.Y, 16});
      result.push_back({prefix + "U", cpu.U, 16});
      result.push_back({prefix + "S", cpu.S, 16});
      result.push_back({prefix + "PC", cpu.PC, 16});
      result.push_back({prefix + "DP", cpu.DP, 8});
      result.push_back({prefix + "CC", cpu.CC, 8});
    };
    append(main_, "");
    append(sub_, "Sub ");
    return result;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const bool display = name.starts_with("Sub ");
    if (display) {
      name.remove_prefix(4);
    }
    auto& cpu = display ? sub_ : main_;
    if (name == "A") {
      cpu.A = static_cast<std::uint8_t>(value);
      return true;
    }
    if (name == "B") {
      cpu.B = static_cast<std::uint8_t>(value);
      return true;
    }
    if (name == "D") {
      cpu.set_d(static_cast<std::uint16_t>(value));
      return true;
    }
    if (name == "X") {
      cpu.X = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "Y") {
      cpu.Y = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "U") {
      cpu.U = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "S") {
      cpu.S = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "PC") {
      cpu.PC = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "DP") {
      cpu.DP = static_cast<std::uint8_t>(value);
      return true;
    }
    if (name == "CC") {
      cpu.CC = static_cast<std::uint8_t>(value);
      return true;
    }
    return false;
  }

  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(ticks_); }
  std::string cpu_name() const override { return "6809"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    auto instruction =
        devices::disassemble_m6809(static_cast<std::uint16_t>(address), [this, address](std::uint16_t pc) {
          auto* machine = main_bus_.machine_;
          return address >= 65536 ? machine->sub_read(pc, false) : machine->read(pc, false);
        });
    return {std::move(instruction.text), instruction.length};
  }
  std::string trace_header() const override { return "6809 PC, instruction, A B X Y U S DP CC"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_sink_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  struct Bus final : MemoryDomain {
    Fm7* machine_ = nullptr;
    bool sub_ = false;
    std::string_view name() const override { return sub_ ? "Sub Bus" : "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      const auto offset = static_cast<std::uint16_t>(address);
      return sub_ ? machine_->sub_read(offset, false) : machine_->read(offset, false);
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const auto offset = static_cast<std::uint16_t>(address);
      if (sub_) {
        machine_->sub_write(offset, value);
      } else {
        machine_->write(offset, value);
      }
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  bool av_, slow_, dos_;
  Link main_link_{*this, false}, sub_link_{*this, true};
  Cpu main_{main_link_}, sub_{sub_link_};
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, 131072> extended_{}, kanji_{};
  std::array<std::uint8_t, 128> banks_{};
  std::array<std::uint8_t, kFont - Video::kPage> work_{};
  std::array<std::uint8_t, kFixed - kBasic> basic_{};
  std::array<std::uint8_t, 512> boot_{};
  std::array<std::uint8_t, 10240> monitor_{};
  std::array<std::uint8_t, 8192> initiate_{}, type_a_{}, type_b_{}, font_{};
  std::int64_t ticks_ = 0, timer_ = 0;
  int main_fraction_ = 0;
  int sub_timer_ = 0, tone_ = 0, beep_ = 0, speaker_ = 0;
  int mask_ = 0, pending_ = 0, key_ = 0, sub_bank_ = 0, segment_ = 0, window_ = 0;
  int sound_event_ = 0;
  int kanji_address_ = 0, sound_cycle_ = 0, sound_fraction_ = 0;
  std::uint8_t latch_ = 0, side_ = 0, drive_ = 0, mode_ = 0;
  bool phase_ = false, motor_ = false, init_enabled_ = false, basic_enabled_ = false;
  bool busy_ = true, attention_ = false, sub_reset_ = false, blank_ = false, sync_ = false, polled_ = false;
  Video video_;
  devices::OneBitBeeper beeper_{"Fujitsu"};
  devices::Ay3891x psg_;
  std::optional<devices::YmOpn> sound_;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"Fujitsu FM-7"};
  fm7::Keyboard keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"t77", "wav", "csw"}},
                                {"drive_0", "Drive 0", devices::with_flux_extensions({"d77", "d88", "td0", "imd"})},
                                {"drive_1", "Drive 1", devices::with_flux_extensions({"d77", "d88", "td0", "imd"})}};
  // The controller and its drives run on when a program looks at them, and at the end of each line.
  void flush_fdc() {
    if (fdc_pending_ > 0) {
      fdc_.clock(fdc_pending_);
      fdc_pending_ = 0;
    }
  }
  devices::Wd1772 fdc_; // as a WD1793
  int fdc_pending_ = 0;
  // 5.25" drives that are at speed within 0.4 seconds: the boot ROM (at &FEDE) gives a drive under half a second to be
  // ready after starting its motor, and takes it for absent after that.
  static constexpr devices::FloppyDriveProfile kDriveProfile{80, 2, 300, 400, 6, 15};
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(kDriveProfile), devices::FloppyDrive(kDriveProfile)};
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::array<std::size_t, 2> disk_slot_{1, 2};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus main_bus_, sub_bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", video_.ram_};
  ByteSpanDomain work_domain_{"Console", work_};
  ByteSpanDomain basic_domain_{"F-BASIC", basic_, false};
  std::array<MemoryDomain*, 6> domains_{&ram_domain_,   &main_bus_,    &sub_bus_,
                                        &video_domain_, &work_domain_, &basic_domain_};
};

std::uint8_t Link::read(std::uint16_t address) {
  ++cycles_;
  if (!sub_ && machine_.ram_access_hook_ && machine_.main_.data_cycle()) {
    machine_.ram_access_hook_(address, false);
  }
  return sub_ ? machine_.sub_read(address, true) : machine_.read(address, true);
}

void Link::write(std::uint16_t address, std::uint8_t value) {
  ++cycles_;
  if (sub_) {
    machine_.sub_write(address, value);
    return;
  }
  if (machine_.ram_access_hook_) {
    machine_.ram_access_hook_(address, true);
  }
  if (machine_.port_write_hook_ && address >= kKeys && address < kBoot) {
    machine_.port_write_hook_(address, value);
  }
  machine_.write(address, value);
}

void Link::instruction_start(std::uint16_t pc) {
  if (sub_) {
    return;
  }
  const auto& cpu = machine_.main_;
  if (machine_.trace_sink_) {
    machine_.trace_sink_({std::format("{:04X} {}", pc, machine_.disassemble(pc).text),
                          std::format("{:02X} {:02X} {:04X} {:04X} {:04X} {:04X} {:02X} {:02X}", cpu.A, cpu.B, cpu.X,
                                      cpu.Y, cpu.U, cpu.S, cpu.DP, cpu.CC)});
  }
  if (machine_.exec_hook_) {
    machine_.exec_hook_(pc);
  }
  if (machine_.step_hook_) {
    machine_.step_hook_({pc, cpu.S, machine_.interrupt_taken_});
  }
  machine_.interrupt_taken_ = false;
}

void Link::interrupt_taken(std::uint16_t vector) {
  if (vector == Cpu::kVecFirq) {
    (sub_ ? machine_.sub_ : machine_.main_).firq = false;
  }
  if (sub_ && vector == Cpu::kVecIrq) {
    machine_.sub_.irq = false;
  }
  if (!sub_) {
    machine_.interrupt_taken_ = true;
  }
}

class Fm7Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Fujitsu ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"fm7",
                                "FM7",
                                "Fujitsu FM-7 / FM-77AV",
                                "FM-7",
                                "Vitrine contributors",
                                "Fujitsu FM-7, FM-NEW7, FM-77AV and FM-8 computers with F-BASIC and two disk drives.",
                                "Fujitsu", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "two Motorola 68B09, 2 MHz", "discrete logic, a processor of its own", "General Instrument AY-3-8910",
         "64K", "cassette, 5.25-inch disk (Fujitsu MB8877A, a WD1793)"},
        {"fm8", "two Motorola 6809, 1.2 MHz", "", "beeper", "", ""},
        {"fm77av", "", "", "Yamaha YM2203 (OPN)", "128K", "3.5-inch disk (Fujitsu MB8877A, a WD1793), cassette"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the Fujitsu computer.", "fm7",
                      {{"fm7", "FM-7"}, {"fmnew7", "FM-NEW7"}, {"fm77av", "FM-77AV"}, {"fm8", "FM-8"}});
      schema.add_enum("boot", "Boot switch", "Start in F-BASIC or boot a disk in drive 0.", "basic",
                      {{"basic", "F-BASIC"}, {"dos", "DOS"}});
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"fm7.basic10",
         "Fujitsu FM-8 F-BASIC 1.0",
         false,
         {{"f3fa8a6adb07224ad2a1def77d5dae9662de0867", 31744, "fm8_fbasic10.rom"}}},
        {"fm7.sub8",
         "Fujitsu FM-8 monitor",
         false,
         {{"9c52052087bf3a41b83d437a51d89b9fcfec2515", 10240, "fm8_subsys_8.rom"}}},
        {"fm7.bas8",
         "Fujitsu FM-8 BASIC boot",
         false,
         {{"fee6fb9c52d22dd7108c68d08c74e2f3ebcb9e4d", 512, "fm8_bootbas8.rom"}}},
        {"fm7.dos8",
         "Fujitsu FM-8 DOS boot",
         false,
         {{"966538fa92c32fc15034576dc480cfa4a339384d", 512, "fm8_bootdos8.rom"}}},
        {"fm7.basic300",
         "Fujitsu FM-7 F-BASIC 3.00",
         false,
         {{"d7e3603b0a2442c7632dad45f9704d9ad71968f5", 31744, "fm7_fbasic300.rom"}}},
        {"fm7.basic302",
         "Fujitsu FM-NEW7 and FM-77AV F-BASIC 3.02",
         false,
         {{"8d5f0cfe7e0d39bf2ab7e4c798a13004769c28b2", 31744, "fmnew7_fbasic302.rom"}}},
        {"fm7.boot_bas",
         "Fujitsu BASIC boot",
         false,
         {{"53b63a301cba7e3030e79c59a4d4291eab6e64b0", 512, "fm7_boot_bas.rom"}}},
        {"fm7.boot_dos",
         "Fujitsu FM-7 DOS boot",
         false,
         {{"616c17155f84fb0e3731a31ef0eb0cbb664a5600", 512, "fm7_boot_dos_a.rom"}}},
        {"fm7.new_dos",
         "Fujitsu FM-NEW7 DOS boot",
         false,
         {{"037e5881bd3fed472a210ee894a6446965a8d2ef", 512, "fmnew7_boot_dos.rom"}}},
        {"fm7.subsys_c",
         "Fujitsu display monitor C",
         false,
         {{"50b7283db6fe1342c6063fc94046283f4feddc1c", 10240, "fm7_subsys_c.rom"}}},
        {"fm7.kanji",
         "Fujitsu Level 1 kanji",
         false,
         {{"bf52d22b119d54410dad4949b0687bb0edf3e143", 131072, "fm7_kanji.rom"}}},
        {"fm7.initiate",
         "Fujitsu FM-77AV initiate",
         false,
         {{"b65987e98a9564a82c85eadb86f0204eee5a5c93", 8192, "fm77av_initiate.rom"}}},
        {"fm7.subsys_a",
         "Fujitsu FM-77AV monitor A",
         false,
         {{"038cb0b42aee9e933b20fccd6f19942e2f476c83", 8192, "fm77av_subsys_a.rom"}}},
        {"fm7.subsys_b",
         "Fujitsu FM-77AV monitor B",
         false,
         {{"0305bdd44e7d9b7b6a17675aff0a3330a08d21a8", 8192, "fm77av_subsys_b.rom"}}},
        {"fm7.subsyscg",
         "Fujitsu FM-77AV character generator",
         false,
         {{"8ab466b1546d023ba54987790a79e9815d2b7bb2", 8192, "fm77av_subsyscg.rom"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Fm7>(params); }
  std::map<std::string, std::string> default_bindings() const override { return fm7::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& fm7_factory() {
  static const Fm7Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
