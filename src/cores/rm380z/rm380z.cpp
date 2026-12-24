// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Research Machines' 380Z of 1978, the first British school computer: a Z80 with 56K of RAM and more at the top, a
// monitor in ROM (COS), a video board of its own and single-density floppy drives for CP/M.
//
//   PORT0 bit 7 = 1                              = 0, as after a reset
//   &0000-&DFFF  RAM                             &0000-&0FFF  COS          &1C00-&1DFF  more of COS 4.0
//                                                &1B00-&1BFF  ports        &4000-&DFFF  RAM, from its start
//   &E000-&EFFF  COS         &F600-&F9FF  more of COS 4.0     &FB00-&FBFF  ports
//   &F000-&F5FF  picture     &FA00-&FAFF  RAM                 &FC00-&FFFF  RAM
//
//   &FBFC PORT0 / keyboard   &FBFD counter       &FBFE PORT1     &FBFF user port    &FB00, &FB01 the graphics board
//   I/O ports: &C0-&C3 FD1771, &C4 the drives' latch, &CC-&CF Z80 CTC (the motors' timer)
//
// Written from the machine's manuals (Research Machines, 1980 and 1983), its ROMs and MAME's driver (src/mame/rm/rm380z.cpp,
// BSD-3-Clause, Wilbert Pol, Gabriele D'Antona and Robin Sergeant). See docs/rm380z.md.

#include "cores/rm380z/rm380z.h"

#include "cores/rm380z/keyboard.h"
#include "cores/rm380z/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using rm380z::AsciiKeyboard;
using rm380z::Video;

constexpr int kClockHz = 4'000'000;
constexpr std::size_t kRamSize = 0xE000;
constexpr std::size_t kHighRamSize = 0x600; // &FA00-&FFFF, less the ports
constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kExtraRomSize = 0x400; // COS 4.0's at &F600
constexpr std::size_t kLowRomSize = 0x200;   // and at &1C00
constexpr std::uint8_t kFloating = 0xFF;

// PORT0, written.
constexpr std::uint8_t kKeyboardReady = 0x01; // 0 clears the keyboard's latch
constexpr std::uint8_t kSingleStepOff = 0x02;
constexpr std::uint8_t kMotorsOff = 0x28; // relays for a recorder to load from and one to save to, with COS 3.4
constexpr std::uint8_t kCharacterMemory = 0x08; // with COS 4.0
constexpr std::uint8_t kHighTone = 0x10; // 2400 Hz to the recorder, or 1200
constexpr std::uint8_t kClearCounter = 0x40;
constexpr std::uint8_t kRamIn = 0x80;
// PORT1, read.
constexpr std::uint8_t kKeyStruck = 0x01; // COS 4.0's
constexpr std::uint8_t kToneClock = 0x02;
constexpr std::uint8_t kResetUp = 0x04;
constexpr std::uint8_t kTapeQuiet = 0x08;
constexpr std::uint8_t kTapeSignal = 0x20;
constexpr std::uint8_t kFrameBlanking = 0x40;
constexpr std::uint8_t kLineBlanking = 0x80;
// The counter, written on the machines with COS 4.0.
constexpr std::uint8_t kSpeaker = 0x40;

constexpr int kStepInstructions = 8; // to a non-maskable interrupt, for the front panel's single step
constexpr int kCounterCycles = 32;   // the tape counter counts 8 us
constexpr int kToneStep = 32;

// The drives' latch.
constexpr std::uint8_t kDriveA = 0x01;
constexpr std::uint8_t kDriveB = 0x02;
constexpr std::uint8_t kSide = 0x10;
constexpr std::uint8_t kMotorTrigger = 0x40; // rising
constexpr int kMotorChannel = 0;             // of the CTC: counts down to the motors' end
// What it counts isn't known. The ROM waits for 16 of them after it has started the motors, and starts them again
// before 160: a sixteenth of a second gives a second and ten.
constexpr int kMotorTick = kClockHz / 16;

constexpr std::string_view kCos34 = "cos34";

// The characters of the SN74S262 that VDU-80's character ROM doesn't have: £ and teletext's arrows and fractions. They
// are drawn here after the table in the firmware manual, for when the chip's own aren't there.
struct SmallCharacter {
  std::size_t code;
  std::array<std::uint8_t, 7> dots; // five wide, from bit 6
};
constexpr SmallCharacter kTeletextCharacters[] = {
    {0x23, {0x18, 0x24, 0x20, 0x70, 0x20, 0x20, 0x7C}}, // £
    {0x5B, {0x00, 0x10, 0x20, 0x7C, 0x20, 0x10, 0x00}}, // left
    {0x5C, {0x40, 0x40, 0x40, 0x58, 0x44, 0x08, 0x1C}}, // half
    {0x5D, {0x00, 0x10, 0x08, 0x7C, 0x08, 0x10, 0x00}}, // right
    {0x5E, {0x00, 0x10, 0x38, 0x54, 0x10, 0x10, 0x00}}, // up
    {0x5F, {0x28, 0x28, 0x7C, 0x28, 0x7C, 0x28, 0x28}}, // #
    {0x60, {0x00, 0x00, 0x00, 0x7C, 0x00, 0x00, 0x00}}, // dash
    {0x7B, {0x40, 0x40, 0x40, 0x48, 0x58, 0x7C, 0x08}}, // quarter
    {0x7C, {0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28}}, // double bar
    {0x7D, {0x60, 0x20, 0x60, 0x28, 0x78, 0x1C, 0x08}}, // three quarters
    {0x7E, {0x00, 0x10, 0x00, 0x7C, 0x00, 0x10, 0x00}}, // divide
};

class Rm380z;

struct Link {
  Rm380z* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return kFloating; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

FluxStationSetup disk_setup() {
  FluxStationSetup setup;
  setup.clock_hz = kClockHz;
  setup.extensions = {"img", "dsk", "imd", "td0", "hfe", "scp", "com"};
  setup.load = [](std::span<const std::uint8_t> image, std::string_view name) {
    return devices::load_cpm_disk(image, name, "rm380z", "rm380z-sd");
  };
  setup.written_as = "img";
  setup.save = [](const devices::FluxDisk& disk, std::string_view name) {
    return devices::write_cpm_disk(disk, name, "rm380z", "img dsk");
  };
  setup.profile = [](const devices::FluxDisk* /*disk*/) {
    auto profile = devices::FloppyDriveProfile::kFloppy525;
    profile.cylinders = 40;
    return profile;
  };
  return setup;
}

std::vector<devices::TapeBlock> read_no_tape(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The 380Z's tapes are WAV or CSW recordings.");
}

class Rm380z final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit Rm380z(const CoreCreateParams& params)
      : MachineBase("380Z", kClockHz, Video::kFrameCycles),
        cos34_(params.sync_settings.get_string("model") == kCos34),
        graphics_(params.sync_settings.get_bool("graphics")), cpu_(Link{this}),
        video_(cos34_ ? Video::Board::kVdu40 : Video::Board::kVdu80), keyboard_(controller_, rm380z::keyboard_rows()),
        cassette_({}, read_no_tape, clock_, kClockHz), disks_(disk_setup()),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { store(address, value); }) {
    load_firmware(params);
    disks_.controller().set_1771(true);
    disks_.controller().set_inverted_bus(true); // the FD1771's data lines are active low, and wired straight to the bus
    disks_.controller().set_external_motor(true);
    timer_.set_zero_count_listener(
        [](void* context, int channel, std::int64_t /*cycle*/) {
          if (channel == kMotorChannel) {
            static_cast<Rm380z*>(context)->turn_motors(false);
          }
        },
        this);

    add_power_buttons();
    disks_.attach(bay_);
    if (cos34_) {
      cassette_.add_buttons(controller_);
      cassette_.set_slot_number(bay_.attach(cassette_));
      offer<TapeDeckStatus>(cassette_);
    }

    add_domain(ram_domain_);
    add_domain(high_ram_domain_);
    add_domain(picture_domain_);
    if (graphics_) {
      add_domain(graphics_domain_);
    }
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveLight>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    if (const auto code = encoder_.sample(keyboard_); code.has_value()) {
      key_code_ = *code;
      key_struck_ = true;
    }
    if (cos34_) {
      cassette_.sample(input);
    }
    video_.set_render(flags.render_video);
    while (frame_cycle_ < frame_cycles_) {
      if (stall_ > 0) {
        --stall_;
      } else {
        cpu_.ExecuteOne();
      }
      if (motors_ && clock_ % kMotorTick == 0) {
        timer_.pulse_trigger(kMotorChannel, clock_);
      }
      if (clock_ % kToneStep == 0) {
        run_tone();
      }
      advance_clock(1);
    }
    video_.end_frame();
    timer_.run_to(clock_);
    disks_.catch_up(clock_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    const std::string& monitor = settings.get_string("monitor");
    video_.set_monitor(monitor == "green"   ? Video::Monitor::kGreen
                       : monitor == "white" ? Video::Monitor::kWhite
                                            : Video::Monitor::kColour);
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("rm380z", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("high_ram", std::span(high_ram_));
      archive.sync("port0", port0_);
      archive.sync("drives", drives_);
      archive.sync("motors", motors_);
      archive.sync("key_code", key_code_);
      archive.sync("key_struck", key_struck_);
      archive.sync("step_count", step_count_);
      archive.sync("stall", stall_);
      archive.sync("counter_start", counter_start_);
      cpu_.sync_state(archive);
      encoder_.sync_state(archive);
      video_.sync_state(archive);
      timer_.sync_state(archive);
      disks_.sync_state(archive);
      beeper_.sync_state(archive);
      if (cos34_) {
        archive.sync("relays_used", relays_used_);
        cassette_.sync_state(archive);
      }
    });
  }

private:
  // ---- firmware ----
  template <std::size_t Size>
  static void load_rom(const CoreCreateParams& params, const std::string& id, std::array<std::uint8_t, Size>& into) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != Size) {
      throw std::runtime_error("The 380Z needs its firmware (" + id + "): see the firmware manager.");
    }
    std::ranges::copy(*rom, into.begin());
  }
  void load_firmware(const CoreCreateParams& params) {
    extra_rom_.fill(kFloating);
    low_rom_.fill(kFloating);
    std::array<std::uint8_t, Video::kCharacterRomSize> characters{};
    load_rom(params, "rm380z.characters", characters);
    if (!cos34_) {
      load_rom(params, "rm380z.cos40", rom_);
      load_rom(params, "rm380z.cos40_f600", extra_rom_);
      load_rom(params, "rm380z.cos40_1c00", low_rom_);
      video_.set_characters(characters);
      return;
    }
    load_rom(params, "rm380z.cos34", rom_);
    const auto own = params.firmware("rm380z.cos34_characters");
    if (own && own->size() == Video::kSmallCharacterSize) {
      std::array<std::uint8_t, Video::kSmallCharacterSize> dots{};
      std::ranges::transform(*own, dots.begin(),
                             [](std::uint8_t line) { return static_cast<std::uint8_t>(line & 0x7C); });
      video_.set_small_characters(dots);
    } else {
      video_.set_small_characters(stand_in_characters(characters));
    }
  }
  // VDU-80's characters in the SN74S262's form, where they are the same.
  static std::array<std::uint8_t, Video::kSmallCharacterSize>
  stand_in_characters(const std::array<std::uint8_t, Video::kCharacterRomSize>& from) {
    constexpr std::size_t kLinesOfOne = 10;
    std::array<std::uint8_t, Video::kSmallCharacterSize> characters{};
    for (std::size_t code = 0; code < 128; ++code) {
      std::copy_n(from.begin() + static_cast<std::ptrdiff_t>(code * 16), kLinesOfOne,
                  characters.begin() + static_cast<std::ptrdiff_t>(code * kLinesOfOne));
    }
    for (const SmallCharacter& drawn : kTeletextCharacters) {
      const auto at = characters.begin() + static_cast<std::ptrdiff_t>(drawn.code * kLinesOfOne);
      std::fill_n(at, kLinesOfOne, std::uint8_t{0});
      std::ranges::copy(drawn.dots, at);
    }
    return characters;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    high_ram_.fill(0);
    encoder_.power_on();
    video_.power_on();
    timer_.reset();
    turn_motors(false);
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    disks_.catch_up(clock_);
    disks_.controller().reset();
    video_.reset();
    key_code_ = 0;
    key_struck_ = false;
    step_count_ = 0;
    stall_ = 0;
    counter_start_ = clock_;
    port0_ = 0;
    drives_ = 0;
    disks_.controller().select(-1, 0, false);
    if (relays_used_) {
      cassette_.motor(false);
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamSize) {
      if ((port0_ & kRamIn) != 0) {
        return ram_[address];
      }
      if (address >= 0x4000) {
        return ram_[address - 0x4000u];
      }
      if (address < kRomSize) {
        return rom_[address];
      }
      return address >= 0x1C00 && address < 0x1C00 + kLowRomSize ? low_rom_[address - 0x1C00u] : kFloating;
    }
    if (address < 0xF000) {
      return rom_[address - 0xE000u];
    }
    if (address < 0xF600) {
      return video_.read(address);
    }
    if (address < 0xFA00) {
      return extra_rom_[address - 0xF600u];
    }
    return is_port(address) ? kFloating : high_ram_[address - 0xFA00u];
  }
  void store(std::uint16_t address, std::uint8_t value) {
    if (address < kRamSize) {
      if ((port0_ & kRamIn) != 0) {
        ram_[address] = value;
      } else if (address >= 0x4000) {
        ram_[address - 0x4000u] = value;
      }
    } else if (address >= 0xFA00) {
      if (!is_port(address)) {
        high_ram_[address - 0xFA00u] = value;
      }
    } else if (address >= 0xF000 && address < 0xF600) {
      video_.write(frame_cycle_, address, value);
    }
  }
  [[nodiscard]] bool is_port(std::uint16_t address) const {
    return address >> 8 == 0xFB || (address >> 8 == 0x1B && (port0_ & kRamIn) == 0);
  }

  // The board lengthens every access to memory by a cycle.
  std::uint8_t fetch(std::uint16_t address) {
    ++stall_;
    if ((port0_ & kSingleStepOff) == 0) {
      ++step_count_;
    }
    cpu_.SetNonMaskableInterrupt(step_count_ == kStepInstructions);
    return peek(address);
  }
  std::uint8_t read(std::uint16_t address) {
    ++stall_;
    return is_port(address) ? read_mapped_port(address & 0xFF) : peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    ++stall_;
    if (is_port(address)) {
      write_mapped_port(address & 0xFF, value);
    } else {
      store(address, value);
    }
  }

  // ---- the ports in memory ----
  std::uint8_t read_mapped_port(int port) {
    switch (port) {
    case 0x00:
      if (!graphics_) {
        return kFloating;
      }
      return static_cast<std::uint8_t>(0xFC | (Video::frame_blanking(frame_cycle_) ? 0 : 1) |
                                       (Video::line_blanking(frame_cycle_) ? 0 : 2));
    case 0xFC:
      polled_ = true;
      return key_code_;
    case 0xFD:
      return cos34_ ? static_cast<std::uint8_t>((clock_ - counter_start_) / kCounterCycles) : video_.read_counter();
    case 0xFE:
      return read_status();
    default:
      return kFloating;
    }
  }
  std::uint8_t read_status() {
    int value = kResetUp;
    if (Video::frame_blanking(frame_cycle_)) {
      value |= kFrameBlanking;
    }
    if (Video::line_blanking(frame_cycle_)) {
      value |= kLineBlanking;
    }
    if (tone_phase(1200)) {
      value |= kToneClock;
    }
    if (!cos34_) {
      polled_ = true;
      if (key_struck_) {
        value |= kKeyStruck;
      }
    } else if (cassette_.playing()) {
      value |= cassette_.ear() ? kTapeSignal | kTapeQuiet : 0;
    } else {
      value |= kTapeQuiet;
    }
    return static_cast<std::uint8_t>(value);
  }
  [[nodiscard]] bool tone_phase(int hertz) const { return (clock_ * hertz * 2 / kClockHz & 1) != 0; }

  void write_mapped_port(int port, std::uint8_t value) {
    switch (port) {
    case 0x00:
      if (graphics_) {
        video_.write_graphics_control(frame_cycle_, value);
      }
      break;
    case 0x01:
      if (graphics_) {
        video_.write_graphics_page(value);
      }
      break;
    case 0xFC:
      write_port0(value);
      break;
    case 0xFD:
      video_.write_counter(frame_cycle_, value);
      if (!cos34_ && (port0_ & kCharacterMemory) == 0) {
        beeper_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
      }
      break;
    case 0xFE:
      video_.write_row(frame_cycle_, value);
      break;
    default:
      break;
    }
  }
  void write_port0(std::uint8_t value) {
    port0_ = value;
    if ((value & kKeyboardReady) == 0) {
      key_code_ = 0;
      key_struck_ = false;
    }
    if ((value & kSingleStepOff) != 0) {
      step_count_ = 0;
    }
    if (cos34_) {
      if ((value & kClearCounter) != 0) {
        counter_start_ = clock_;
      }
      // COS 3.4E/M never closes a relay, so its recorder is worked by hand until a program does.
      const bool closed = (value & kMotorsOff) != kMotorsOff;
      relays_used_ = relays_used_ || closed;
      if (relays_used_) {
        cassette_.motor(closed);
      }
    }
    video_.set_control(frame_cycle_, value);
  }

  // The tone that goes to the recorder. Its two frequencies come from one divider, so a change is in step with it.
  void run_tone() {
    if (cos34_ && cassette_.tape_recording()) {
      cassette_.output(tone_phase((port0_ & kHighTone) != 0 ? 2400 : 1200));
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint16_t address) {
    const int port = address & 0xFF;
    if ((port & 0xFC) == 0xC0) {
      disks_.catch_up(clock_);
      return disks_.controller().read(port & 3);
    }
    if ((port & 0xFC) == 0xCC) {
      return timer_.read(port & 3, clock_);
    }
    return kFloating;
  }
  void write_port(std::uint16_t address, std::uint8_t value) {
    debug_.port_write(address, value);
    const int port = address & 0xFF;
    if ((port & 0xFC) == 0xC0) {
      disks_.catch_up(clock_);
      disks_.controller().write(port & 3, value);
    } else if ((port & 0xFC) == 0xC4) {
      write_drives(value);
    } else if ((port & 0xFC) == 0xCC) {
      timer_.write(port & 3, value, clock_);
    }
  }
  void write_drives(std::uint8_t value) {
    disks_.catch_up(clock_);
    if ((value & kMotorTrigger) != 0 && (drives_ & kMotorTrigger) == 0) {
      turn_motors(true);
    }
    drives_ = value;
    const int selected = (value & kDriveA) != 0 ? 0 : (value & kDriveB) != 0 ? 1 : -1;
    disks_.controller().select(selected, (value & kSide) != 0 ? 1 : 0, false);
  }
  // The timer runs while they do.
  void turn_motors(bool on) {
    motors_ = on;
    for (int drive = 0; drive < FluxStation::kDrives; ++drive) {
      disks_.drive(drive).motor_on = on;
    }
  }

  // ---- emu::OnScreenKeyboard and emu::DriveLight ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rm380z"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return encoder_.caps_lock() ? std::vector<std::string>{"Key Caps Lock"} : std::vector<std::string>{};
  }
  [[nodiscard]] bool light_on() const override { return disks_.light_on() || cassette_.light_on(); }
  [[nodiscard]] std::string light_label() const override {
    return disks_.light_on() ? disks_.light_label() : cassette_.light_label();
  }

  const bool cos34_;
  const bool graphics_; // the high resolution board is in
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kExtraRomSize> extra_rom_{};
  std::array<std::uint8_t, kLowRomSize> low_rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kHighRamSize> high_ram_{};

  Cpu cpu_;
  Video video_;
  MatrixKeyboard keyboard_;
  AsciiKeyboard encoder_;
  Cassette cassette_;
  FluxStation disks_;
  SlotBay bay_;
  devices::Z80Ctc timer_;
  devices::OneBitBeeper beeper_{"speaker"};

  std::uint8_t port0_ = 0;
  std::uint8_t drives_ = 0;
  bool motors_ = false;
  bool relays_used_ = false; // the recorder's
  std::uint8_t key_code_ = 0;
  bool key_struck_ = false;
  int step_count_ = 0;             // instructions since the single step was asked for
  int stall_ = 0;                  // cycles the CPU still waits
  std::int64_t counter_start_ = 0; // when the tape counter was cleared

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain high_ram_domain_{"High RAM", std::span<std::uint8_t>(high_ram_)};
  ByteSpanDomain picture_domain_{"Picture", video_.text()};
  ByteSpanDomain graphics_domain_{"Graphics", video_.graphics()};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }

class Rm380zFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"rm380z",
                                "",
                                "380Z",
                                "Research Machines 380Z",
                                "Vitrine contributors",
                                "The black case in the corner of a British classroom: CP/M and BASIC from floppy disks, and "
                                "a front panel on the screen.",
                                "Research Machines",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "TTL (VDU-80), 40x24 or 80x24 characters; HRG board, 320x192 in 4 of 256 colours",
         "Speaker, 1 bit", "56K + 1.5K, 16K graphics", "5.25-inch disks"},
        {"cos34", "", "TTL (VDU-40, SN74S262 characters), 40x24 characters; HRG board, 320x192 in 4 of 256 colours",
         "None", "", "5.25-inch disks, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine by the version of its monitor, COS, and of its video board.", "cos40",
                      {{std::string(kCos34), "380Z, COS 3.4 (40 columns)"}, {"cos40", "380Z, COS 4.0 (80 columns)"}});
      schema.add_bool("graphics", "High resolution graphics board", "The HRG board, in the machine.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Speaker volume", "The speaker.", 50, 0, 100);
      schema.add_enum("monitor", "Monitor", "The text is white on a colour monitor too.", "colour",
                      {{"colour", "Colour"}, {"white", "Black and white"}, {"green", "Green"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"rm380z.cos40", "380Z COS 4.0B/M", true, {{"0b29cb2a3b7eaa3770b34f08c4fd42844f42700f", kRomSize, "COS 4.0B/M"}}},
        {"rm380z.cos40_f600",
         "380Z COS 4.0B/M, &F600",
         true,
         {{"490a0c834b0da392daf782edc7d51ca8f0668b1a", kExtraRomSize, "COS 4.0B/M, &F600"}}},
        {"rm380z.cos40_1c00",
         "380Z COS 4.0B/M, &1C00",
         true,
         {{"9689c1c1faa62c56def999cbedbbb0c8d928dcff", kLowRomSize, "COS 4.0B/M, &1C00"}}},
        {"rm380z.characters",
         "380Z VDU-80 character ROM",
         true,
         {{"289a919871d30c5e832d22244bcac1dcfd544baa", Video::kCharacterRomSize, "C-GEN-22"}}},
        {"rm380z.cos34", "380Z COS 3.4E/M", false, {{"3177b28793d5a348c94fd0ae6393d74e2e9a8662", kRomSize, "COS 3.4E/M"}}},
        {"rm380z.cos34_characters",
         "380Z VDU-40 character generator (SN74S262)",
         false,
         {{"1234558418a5c7a9823d54a93d0c7f63bd8a490a", Video::kSmallCharacterSize, "SN74S262, drawn by hand"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(rm380z::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Rm380z>(params);
  }
};

} // namespace

const emu::CoreFactory& rm380z_factory() {
  static const Rm380zFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
