// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Angelo Salese
// Derived from: MAME src/mame/nec/pc8801.cpp (memory map and I/O)
// Derived from: MAME src/mame/nec/pc88_alu.cpp (graphics operations)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88/pc88.h"

#include "common/hash.h"
#include "cores/pc88/cassette.h"
#include "cores/pc88/firmware.h"
#include "cores/pc88/keyboard.h"
#include "cores/pc88/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/i8257/i8257.h"
#include "devices/io/upd1990a/upd1990a.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/ymopn/ymopn.h"
#include "devices/storage/drives/pc80s31/pc80s31.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/pc88_tape/pc88_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

constexpr int kClock = 4'000'000;
constexpr int kWindow = 0x8000;
constexpr int kFourthRom = 0x6000;
constexpr int kGraphics = 0xC000;
constexpr int kText = 0xF000;
constexpr int kPlane = pc88::Video::kPlane;
constexpr int kDisplayChannel = 2;
constexpr int kFrameRate = 60;
constexpr int kTimerRate = 600;
constexpr int kBeeperRate = 2400;
constexpr int kSerialIrq = 1;
constexpr int kRetraceIrq = 2;
constexpr int kClockIrq = 4;
constexpr int kSoundIrq = 16;
constexpr int kBeeperEnable = 0x20;
constexpr int kSpeakerLevel = 0x80;
constexpr int kFastText = 0x10;
constexpr int kAnaloguePalette = 0x20;
constexpr int kExtendedGraphics = 0x40;
constexpr int kMaskSound = 0x80;
constexpr int kAluEnable = 0x80;
constexpr int kRamRead = 1;
constexpr int kRamWrite = 0x10;

enum Port {
  kCalendar = 0x10,
  kData = 0x20,
  kSerial,
  kMode = 0x30,
  kGraphicsMode,
  kMisc,
  kLogic = 0x34,
  kAlu,
  kSystem = 0x40,
  kSound = 0x44,
  kCrt = 0x50,
  kCommand,
  kBackground,
  kMask,
  kPalette,
  kPlaneSelect = 0x5C,
  kDma = 0x60,
  kSpeed = 0x6E,
  kPage = 0x70,
  kExtension,
  kIncrement = 0x78,
  kRamMode = 0xE2,
  kRamBank,
  kPriority,
  kInterrupts = 0xE6,
  kKanji = 0xE8,
  kDictionary = 0xF0,
  kDictionaryControl,
  kDisk = 0xFC
};

class Pc88;

struct Link {
  Pc88* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The NEC machines share the 4 MHz peripheral bus. DMA holds the
// main Z80 while the 8257 fetches a row for the uPD3301.
class Pc88 final : public Core,
                   private devices::I8257Host,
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
  explicit Pc88(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), pc80_(model_.starts_with("pc8001")),
        mk2_(model_ == "pc8001mk2"), enhanced_(!pc80_ && model_ != "pc8801" && model_ != "pc8801mk2"),
        opna_(model_ == "pc8801mh" || model_ == "pc8801fa" || model_ == "pc8801ma"),
        high_(!pc80_ && params.sync_settings.get_bool("high")),
        clock_(opna_ && params.sync_settings.get_bool("fast") ? 2 * kClock : kClock), video_(high_),
        keyboard_(controller_, enhanced_), deck_(tape_link_, clock_ / 3'500'000.0) {
    const auto& chips = pc88::chips(model_);
    const auto load = [&](const char* id, std::span<std::uint8_t> target, bool optional = false) {
      const auto data = id && params.firmware ? params.firmware(std::string("pc88.") + id) : std::nullopt;
      if (data && data->size() == target.size()) {
        std::copy(data->begin(), data->end(), target.begin());
        return true;
      }
      if (!optional) {
        throw std::runtime_error(std::string("Missing NEC firmware for ") + id);
      }
      return false;
    };
    rom_.fill(0xFF);
    basic_.fill(0xFF);
    kanji_.fill(0xFF);
    load(chips[0], std::span(basic_).first(pc80_ && !mk2_ ? kFourthRom : kWindow));
    if (!pc80_) {
      load(chips[1], std::span(rom_).first(kWindow));
      for (int i = 0; i < (enhanced_ ? 4 : 1); ++i) {
        load(chips[2 + i], std::span(rom_).subspan(kWindow + i * 8192, 8192));
      }
    }
    const bool kanji = !pc80_ && load("kanji", std::span(kanji_).first(131072), true);
    load(chips[7], std::span(kanji_).last(131072), true);
    if (kanji && model_ != "pc8801") {
      std::copy_n(kanji_.begin() + 0x1000, video_.font_.size(), video_.font_.begin());
    } else {
      load("font", video_.font_);
    }
    if (model_ == "pc8801ma") {
      dictionary_.resize(0x80000, 0xFF);
      load("dictionary", dictionary_, true);
    }
    video_.packed_ = mk2_;
    const auto& settings = params.sync_settings;
    fast_tape_ = !pc80_ && !settings.get_bool("nbasic");
    dip1_ = 0xD2 | (settings.get_bool("nbasic") ? 0 : 1) | (settings.get_bool("columns40") ? 4 : 0) |
            (settings.get_bool("rows20") ? 8 : 0);
    dip2_ = enhanced_ && !settings.get_bool("v1") ? 0x79 : 0xF9;
    if (mk2_) {
      dip1_ = settings.get_bool("nbasic") ? 0xFE : 0xFF;
      dip2_ = 0xFF;
    }
    bus_.machine_ = this;
    synth_.set_rates(clock_, kAudioSampleRate);
    beeper_.set_volume(30);
    if (opna_) {
      std::array<std::uint8_t, 8192> rhythm{};
      load("rhythm", rhythm);
      sound_.emplace(2 * kClock / clock_, rhythm);
    } else if (enhanced_) {
      sound_.emplace();
    }
    tape_link_.machine_ = this;
    if (!pc80_ || mk2_) {
      const char* id = "pc88.disk";
      if (model_ == "pc8801mh" || model_ == "pc8801ma") {
        id = "pc88.ma_disk";
      } else if (model_ == "pc8801mk2mr") {
        id = "pc88.mr_disk";
      } else if (model_ == "pc8801mk2fr" || model_ == "pc8801fa") {
        id = "pc88.fr_disk";
      }
      if (const auto disk = params.firmware(id)) {
        unit_.install(*disk);
        slots_.push_back({"drive_0", "Drive 0", {"d88", "88d"}});
        slots_.push_back({"drive_1", "Drive 1", {"d88", "88d"}});
      }
    }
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
  KeyboardStyle keyboard_style() const override { return {"pc88"}; }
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
  Rational refresh_rate() const override { return {60, 1}; }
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
    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && tape_held_[index] == 0) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    if (sound_) {
      sound_->inputs(keyboard_.directions(), keyboard_.triggers());
    }
    polled_ = false;
    start_ = now();
    fraction_ += clock_;
    const int frame_cycles = fraction_ / kFrameRate;
    fraction_ %= kFrameRate;
    const int lines = video_.lines();
    const int top = (lines - video_.active()) / 2;
    for (int line = 0; line < lines; ++line) {
      blank_ = line < top || line >= top + video_.active();
      if (line == top + video_.active()) {
        pending_ |= kRetraceIrq; // VRTC, priority 1
      }
      cassette_.advance(now());
      if (cassette_.ready()) {
        pending_ |= kSerialIrq;
      }
      video_.line(line, flags.render_video);
      dma_.set_dreq(kDisplayChannel, video_.crt_.requesting());
      const int cycles = (line + 1) * frame_cycles / lines - line * frame_cycles / lines;
      for (int cycle = 0; cycle < cycles; ++cycle) {
        if (clock_ == kClock || (now() & 1) == 0) {
          unit_.clock();
        }
        if (dma_.active() && (clock_ == kClock || (now() & 1) == 0)) {
          dma_.clock();
        }
        if ((timer_ += kTimerRate) >= clock_) {
          timer_ -= clock_;
          pending_ |= kClockIrq; // 600 Hz clock interrupt
        }
        if ((tone_ += 2 * kBeeperRate) >= clock_) {
          tone_ -= clock_;
          phase_ = !phase_;
          speaker();
        }
        if (now() - start_ >= sound_event_) {
          flush_sound();
        }
        cpu_.FlagI = requests() != 0;
        if (reset_held_ || dma_.hrq() || wait_ > 0) {
          if (wait_ > 0) {
            --wait_;
          }
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
      }
      if (sound_) {
        flush_sound();
      }
    }
    if (sound_) {
      sound_->end_frame();
      sound_event_ = sound_->next_event();
    }
    rtc_.advance(frame_cycles, clock_);
    video_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(frame_cycles);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      expansion_.fill(0);
      video_.gram_.fill(0);
      text_.fill(0);
    }
    if (sound_) {
      sound_->reset();
      sound_event_ = sound_->next_event();
    }
    unit_.reset();
    cassette_.reset();
    cpu_.ResetLine();
    dma_.reset();
    video_.reset();
    registers_.fill(0);
    registers_[kPage] = 0x80;
    registers_[kExtension] = 0xFF;
    registers_[kMisc] = 0x80;
    registers_[kDictionaryControl] = 1;
    plane_ = 3;
    pending_ = enabled_ = priority_ = wait_ = 0;
    latch_.fill(0);
  }

  void flush_sound() {
    sound_->run_to(static_cast<int>(now() - start_), synth_);
    sound_event_ = sound_->next_event();
    if (sound_->interrupt() && (registers_[kMisc] & kMaskSound) == 0) {
      pending_ |= kSoundIrq;
    } else {
      pending_ &= ~kSoundIrq;
    }
  }

  int requests() const { return pending_ & (enabled_ | kSoundIrq) & ((1 << priority_) - 1); }

  std::uint8_t acknowledge() {
    if (requests() == 0) {
      return 0xFF;
    }
    const int level = std::countr_zero(static_cast<unsigned>(requests()));
    pending_ &= ~(1 << level);
    return static_cast<std::uint8_t>(level * 2); // 8214 through the 8212 vector latch
  }

  void speaker() {
    const int control = registers_[kSystem];
    beeper_.set_level(synth_, static_cast<std::uint32_t>(now() - start_),
                      ((control & kBeeperEnable) != 0 && phase_) || (!pc80_ && (control & kSpeakerLevel) != 0));
  }

  bool alu() const {
    return enhanced_ && (registers_[kMisc] & kExtendedGraphics) != 0 && (registers_[kAlu] & kAluEnable) != 0;
  }

  int window(int address) const {
    if (!pc80_ && address >= kWindow && address < kWindow + 1024 && (video_.control_ & 6) == 0) {
      return (registers_[kPage] * 256 + address - kWindow) & 65535;
    }
    return address;
  }

  bool fast_text(int address) const { return enhanced_ && address >= kText && (registers_[kMisc] & kFastText) != 0; }

  std::uint8_t peek_bus(std::uint16_t address) const {
    if (pc80_) {
      // PC-8001mkII port 31 selects the upper 8 KiB of N80-BASIC
      // and can replace the complete low bank with expansion RAM.
      if (mk2_ && address >= kWindow && address < kGraphics && plane_ == 0) {
        return video_.gram_[address - kWindow];
      }
      if (address >= kWindow || (mk2_ && (video_.control_ & 2) != 0)) {
        return ram_[address];
      }
      return address >= kFourthRom && (video_.control_ & 1) == 0 ? 0xFF : basic_[address];
    }
    if (address < kWindow) {
      if ((registers_[kRamMode] & kRamRead) != 0) {
        return registers_[kRamBank] < 4 ? expansion_[registers_[kRamBank] * kWindow + address] : 0xFF;
      }
      if ((video_.control_ & 2) != 0) {
        return ram_[address];
      }
      if ((video_.control_ & 4) != 0) {
        return basic_[address];
      }
      if (address >= kFourthRom && (registers_[kExtension] & 1) == 0) {
        return rom_[kWindow + (registers_[kMisc] & 3) * 8192 + address - kFourthRom];
      }
      return rom_[address];
    }
    if (address >= kGraphics && plane_ < 3) {
      return video_.gram_[plane_ * kPlane + address - kGraphics];
    }
    // MA dictionary overlays work RAM on reads only (pc8801ma_state::wram_c000_r).
    if (address >= kGraphics && !dictionary_.empty() && (registers_[kDictionaryControl] & 1) == 0) {
      return dictionary_[(registers_[kDictionary] & 31) * kPlane + address - kGraphics];
    }
    const int offset = window(address);
    return fast_text(offset) ? text_[offset - kText] : ram_[offset];
  }

  std::uint8_t read(std::uint16_t address) {
    if (address >= kGraphics && alu()) {
      int match = 255;
      for (int plane = 0; plane < 3; ++plane) {
        latch_[plane] = video_.gram_[plane * kPlane + address - kGraphics];
        match &= latch_[plane] ^ ((registers_[kAlu] & (1 << plane)) != 0 ? 0 : 255);
      }
      return static_cast<std::uint8_t>(match);
    }
    return peek_bus(address);
  }

  void alu_write(int offset, std::uint8_t value) {
    const int mode = registers_[kAlu] & 0x30;
    for (int plane = 0; plane < 3; ++plane) {
      auto& target = video_.gram_[plane * kPlane + offset];
      if (mode == 0x10) {
        target = latch_[plane];
      } else if (mode == 0x20 && plane == 0) {
        target = latch_[1];
      } else if (mode == 0x30 && plane == 1) {
        target = latch_[0];
      } else if (mode == 0) {
        // Each bit pair chooses reset, set, invert or keep.
        switch ((registers_[kLogic] >> plane) & 0x11) {
        case 0:
          target &= static_cast<std::uint8_t>(~value);
          break;
        case 1:
          target |= value;
          break;
        case 0x10:
          target ^= value;
          break;
        }
      }
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (pc80_) {
      if (mk2_ && address >= kWindow && address < kGraphics && plane_ == 0) {
        video_.gram_[address - kWindow] = value;
      } else if (address >= kWindow || (mk2_ && (video_.control_ & 2) != 0)) {
        ram_[address] = value;
      }
      return;
    }
    if (address < kWindow && (registers_[kRamMode] & kRamWrite) != 0) {
      if (registers_[kRamBank] < 4) {
        expansion_[registers_[kRamBank] * kWindow + address] = value;
      }
      return;
    }
    const int offset = window(address);
    if (address >= kGraphics && alu()) {
      alu_write(address - kGraphics, value);
    } else if (address >= kGraphics && plane_ < 3) {
      video_.gram_[plane_ * kPlane + address - kGraphics] = value;
    } else if (fast_text(offset)) {
      text_[offset - kText] = value;
    } else {
      ram_[offset] = value;
    }
  }

  std::uint8_t dma_memory_read(std::uint16_t address) override {
    return fast_text(address) ? text_[address - kText] : ram_[address];
  }
  void dma_memory_write(std::uint16_t, std::uint8_t) override {}
  std::uint8_t dma_io_read(int, std::uint16_t) override { return 0xFF; }
  void dma_verify(int, std::uint16_t) override {}
  void dma_hrq(bool asserted) override { dma_.set_hlda(asserted); }
  void dma_tc(bool) override {}
  void dma_dack(int, bool) override {}
  void dma_io_write(int channel, std::uint16_t, std::uint8_t value) override {
    if (channel == kDisplayChannel) {
      video_.crt_.accept(value);
      dma_.set_dreq(channel, video_.crt_.requesting());
    }
  }

  std::uint8_t in(int port) {
    port &= 255;
    if (port >= kDisk) {
      return unit_.read(port);
    }
    if (sound_ && port >= kSound && port < kSound + (opna_ ? 4 : 2)) {
      flush_sound();
      if ((port & 1) != 0 && (registers_[kSound] == 14 || registers_[kSound] == 15)) {
        polled_ = true;
      }
      return sound_->read(port - kSound);
    }
    if (port < kCalendar) {
      polled_ = true;
      return keyboard_.read(port);
    }
    if (port >= kDma && port <= kDma + 8) {
      return dma_.read(static_cast<std::uint16_t>(port - kDma));
    }
    if (port >= kKanji && port < kKanji + 8 && (port & 2) == 0) {
      const int base = port & ~3;
      const int word = registers_[base] | (registers_[base + 1] << 8);
      return kanji_[(base - kKanji) * 32768 + word * 2 + ((port & 1) ^ 1)];
    }
    switch (port) {
    case kData:
      pending_ &= ~kSerialIrq;
      return cassette_.receive();
    case kSerial:
      cassette_.advance(now());
      return cassette_.status();
    case kMode:
      return pc80_ && !mk2_ ? 0xFF : dip1_;
    case kGraphicsMode:
      return pc80_ && !mk2_ ? 0xFF : dip2_;
    case kSystem: {
      cassette_.advance(now());
      // CTRL bit 3 disables the boot search when the drive is empty.
      const int switches = pc80_ ? 0 : (unit_.drives_[0].disk ? 0xC0 : 0xC8) | (high_ ? 0 : 2);
      return static_cast<std::uint8_t>(switches | (cassette_.carrier() ? 4 : 0) | (rtc_.output() ? 16 : 0) |
                                       (blank_ ? 32 : 0));
    }
    case kCommand:
      return video_.crt_.status();
    case kPlaneSelect:
      return static_cast<std::uint8_t>(0xF8 | (plane_ == 3 ? 0 : 1 << plane_));
    case kSpeed:
      return opna_ ? (clock_ == kClock ? 0x90 : 0x10) : 0xFF;
    case kRamMode:
      return static_cast<std::uint8_t>(~(registers_[port] & 0x11));
    case kRamBank:
    case kMisc:
    case kPage:
    case kExtension:
      return registers_[port];
    default:
      return 0xFF;
    }
  }

  void out(int port, std::uint8_t value) {
    port &= 255;
    if (port >= kDisk) {
      unit_.write(port, value);
      return;
    }
    if (sound_ && port >= kSound && port < kSound + (opna_ ? 4 : 2)) {
      flush_sound();
      sound_->write(port - kSound, value);
      flush_sound();
    }
    registers_[port] = value;
    if (port >= kDma && port <= kDma + 8) {
      dma_.write(static_cast<std::uint16_t>(port - kDma), value);
    } else if (!pc80_ && port >= kPalette && port < kPlaneSelect) {
      video_.palette(port - kPalette, value, (registers_[kMisc] & kAnaloguePalette) != 0);
    } else if ((!pc80_ || mk2_) && port >= kPlaneSelect && port <= kPlaneSelect + 3) {
      plane_ = (registers_[kMisc] & kExtendedGraphics) != 0 ? 3 : port - kPlaneSelect;
    }
    switch (port) {
    case kSerial:
      cassette_.command(value);
      break;
    case kData:
      cassette_.advance(now());
      cassette_.transmit(value);
      break;
    case kMode:
      cassette_.advance(now());
      cassette_.mode(value, now());
      video_.wide_ = (value & 1) == 0;
      break;
    case kGraphicsMode:
      if (!pc80_ || mk2_) {
        video_.control_ = value;
      }
      break;
    case kMisc:
      if ((value & kExtendedGraphics) != 0) {
        plane_ = 3;
      }
      break;
    case kSystem:
      rtc_.pins(registers_[kCalendar], (value & 2) != 0, (value & 4) != 0);
      speaker();
      break;
    case kCrt:
    case kCommand:
      video_.crt_.write(port == kCommand, value);
      break;
    case kBackground:
      video_.background_ = value;
      video_.palette(8, value, false);
      break;
    case kMask:
      video_.mask_ = value;
      break;
    case kIncrement:
      ++registers_[kPage];
      break;
    case kPriority:
      priority_ = (value & 8) != 0 ? 8 : value & 7;
      break;
    case kInterrupts:
      // PC-8001 irq_mask_w reverses the three lowest request lines.
      enabled_ = ((value & 1) << 2) | (value & 2) | ((value & 4) >> 2);
      break;
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("pc88", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("text", std::span(text_));
      archive.sync_array("registers", std::span(registers_));
      archive.sync_array("expansion", std::span(expansion_));
      archive.sync_array("latch", std::span(latch_));
      archive.sync("plane", plane_);
      archive.sync("timer", timer_);
      archive.sync("tone", tone_);
      archive.sync("phase", phase_);
      archive.sync("wait", wait_);
      archive.sync("priority", priority_);
      archive.sync("enabled", enabled_);
      archive.sync("pending", pending_);
      archive.sync("blank", blank_);
      archive.sync("fraction", fraction_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      dma_.sync_state(archive);
      rtc_.sync_state(archive);
      beeper_.sync_state(archive);
      if (sound_) {
        sound_->sync_state(archive);
        sound_event_ = sound_->next_event();
      }
      unit_.sync_state(archive);
      archive.sync_array("tape_held", std::span(tape_held_));
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "pc88/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      cassette_.sync_state(archive);
      for (std::size_t d = 0; d < disks_.size(); ++d) {
        disks_[d].sync_state(archive, "pc88/disk" + std::to_string(d));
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
    Pc88* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (cassette_.motor() && !deck_.recording()) {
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
    unit_.drives_[d].disk = entry != nullptr ? entry->value : nullptr;
  }
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int drive = disk_of(slot); drive >= 0) {
      auto disk = std::make_shared<devices::Pc80s31::Disk>(unit_.decode(std::move(image)));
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
    auto blocks = devices::read_pc88_tape(image, name, fast_tape_);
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
      return Written{devices::Pc80s31::encode(*entry.value), "d88"};
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  [[nodiscard]] bool floppy_active() const {
    return unit_.active() || unit_.drives_[0].motor_on || unit_.drives_[1].motor_on;
  }
  bool light_on() const override { return deck_.playing() || deck_.recording() || floppy_active(); }
  std::string light_label() const override { return floppy_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the 5.25" minifloppy drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (const auto& drive : unit_.drives_) {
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
    const auto& d = unit_.drives_[static_cast<std::size_t>(drive & 1)];
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = unit_.drives_[d].disk.get();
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

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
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
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    Pc88* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  std::string model_;
  bool pc80_, mk2_, enhanced_, opna_, high_;
  bool fast_tape_ = false;
  int clock_;
  pc88::Video video_;
  Cpu cpu_{Link{this}};
  devices::I8257 dma_{*this};
  devices::Upd1990a rtc_;
  devices::OneBitBeeper beeper_{"NEC"};
  std::optional<devices::YmOpn> sound_;
  int sound_event_ = 0x3FFFFFFF;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"NEC PC-8001 / PC-8801"};
  pc88::Keyboard keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 65536> ram_{}, rom_{};
  std::array<std::uint8_t, 32768> basic_{};
  std::array<std::uint8_t, 4096> text_{};
  std::array<std::uint8_t, 131072> expansion_{};
  std::vector<std::uint8_t> dictionary_;
  std::array<std::uint8_t, 262144> kanji_{};
  std::array<std::uint8_t, 256> registers_{};
  std::array<std::uint8_t, 3> latch_{};
  int plane_ = 3, priority_ = 0, enabled_ = 0, pending_ = 0;
  int timer_ = 0, tone_ = 0, wait_ = 0, fraction_ = 0;
  std::uint8_t dip1_ = 0, dip2_ = 0;
  bool phase_ = false, blank_ = false, polled_ = false;
  std::int64_t start_ = 0;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  pc88::Cassette cassette_{deck_, clock_};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"t88", "cmt", "cas", "wav", "csw"}}};
  devices::Pc80s31 unit_;
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::array<std::size_t, 2> disk_slot_{1, 2};
  std::array<MediaQueue<std::shared_ptr<devices::Pc80s31::Disk>>, 2> disks_;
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
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", text_};
  ByteSpanDomain gram_domain_{"GRAM", video_.gram_};
  ByteSpanDomain monitor_domain_{"N88-BASIC", rom_, false};
  ByteSpanDomain basic_domain_{"N-BASIC", basic_, false};
  std::array<MemoryDomain*, 6> domains_{&ram_domain_,     &bus_,         &video_domain_,
                                        &monitor_domain_, &gram_domain_, &basic_domain_};
};

void Link::OnExecFetch(std::uint16_t) {}
std::uint8_t Link::FetchDB() { return machine_->acknowledge(); }

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  if (machine_->clock_ == kClock) {
    ++machine_->wait_; // M1 memory wait
  }
  return machine_->read(address);
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out(port, value);
}

class Pc88Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pc88",
                                "PC88",
                                "NEC PC-8001 / PC-8801",
                                "PC-88",
                                "Vitrine contributors",
                                "NEC PC-8001 and PC-8801 computers including the mkII SR, FR, MR, MH, FA and MA.",
                                "NEC"};
    return kInfo;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the NEC computer.", "pc8801mk2sr",
                      {{"pc8801mk2sr", "PC-8801mkII SR"},
                       {"pc8801", "PC-8801"},
                       {"pc8001", "PC-8001"},
                       {"pc8801mh", "PC-8801MH"},
                       {"pc8801mk2", "PC-8801mkII"},
                       {"pc8801mk2fr", "PC-8801mkII FR"},
                       {"pc8801mk2mr", "PC-8801mkII MR"},
                       {"pc8801fa", "PC-8801FA"},
                       {"pc8001mk2", "PC-8001mkII"},
                       {"pc8801ma", "PC-8801MA"}});
      schema.add_bool("high", "24 kHz monitor", "Enable 400-line monochrome graphics on the PC-8801.", false);
      schema.add_bool("fast", "8 MHz", "Run the MH, FA or MA at twice the standard CPU speed.", true);
      schema.add_bool("nbasic", "N-BASIC", "Start the PC-8801 in compatibility mode.", false);
      schema.add_bool("v1", "V1 mode", "Select the earlier N88-BASIC on models with V2.", false);
      schema.add_bool("columns40", "40 columns", "Start in wide text mode.", false);
      schema.add_bool("rows20", "20 rows", "Start with extra line spacing.", false);
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override { return pc88::firmware(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Pc88>(params); }
  std::map<std::string, std::string> default_bindings() const override { return pc88::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& pc88_factory() {
  static const Pc88Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
