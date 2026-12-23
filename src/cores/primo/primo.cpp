// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Primo, designed at the SZTAKI in Budapest and made by Microkey from 1984: a U880 (Z80) with BASIC in 16K of ROM,
// 16K to 48K of RAM, a picture of 256x192 dots without colour, a speaker, a cassette recorder and a frame interrupt.
//
//   &0000  ROM, 16K
//   &4000  RAM: 16K (32), 32K (48) or 48K (64). The last 16K holds the picture, always at &C000 too.
//
// The CPU and the picture share that last 16K: while a line is shown, the CPU waits for the picture's fetches. The
// rest of the RAM, and all of it in the borders, runs at full speed.
//
// Written from the manufacturer's hardware description and schematic (Primo füzetek), with the files' formats and the
// key matrix as MAME's driver documents them (src/mame/microkey/primo.cpp, BSD-3-Clause, Krzysztof Strzecha). See
// docs/primo.md.

#include "cores/primo/primo.h"

#include "cores/primo/colour_adapter.h"
#include "cores/primo/joystick.h"
#include "cores/primo/keyboard.h"
#include "cores/primo/tape_files.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/cbm_drive.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/snapshot/primo/primo_program.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// One 15 MHz crystal: a dot takes two clocks, the CPU's cycle six, or four on a machine made faster.
constexpr int kClockHz = 15'000'000;
constexpr int kDotClocks = 2;
constexpr int kCellClocks = 8 * kDotClocks;
constexpr int kNormalCycle = 6;
constexpr int kFastCycle = 4;
constexpr int kLineDots = 480;
constexpr int kLineClocks = kLineDots * kDotClocks;
constexpr int kLines = 312;
constexpr int kFrameClocks = kLines * kLineClocks;

constexpr int kColumns = 32;
constexpr int kPictureDots = kColumns * 8;
constexpr int kVisibleDots = 390; // 52 us
constexpr int kLeftBorder = 65;
constexpr int kVisibleLines = 288;
constexpr int kVirtualWidth = 384; // 390 dots at 7.5 MHz, on a PAL line of square dots

// A frame begins here with the vertical blanking, which raises the interrupt.
struct Picture {
  int lines;
  int blank_lines;  // before the first of them
  int top_border;   // visible lines before them
  std::size_t base; // in a display page
};
constexpr Picture kSmallPicture = {192, kLines - 192, 45, 0x0800};
constexpr Picture kTallPicture = {256, kLines - 256, 13, 0x0000};
constexpr std::size_t kPageSize = 0x2000;

// The picture's memory cycle begins an eighth into each byte's time. The CPU's request, half a cycle into its own,
// must wait for its end and for its own strobes.
constexpr int kFetchStart = 2;
constexpr int kFetchLength = 7;
constexpr int kStrobeDelay = 3;

constexpr std::size_t kBank = 0x4000;
constexpr std::uint16_t kRamBase = 0x4000;
constexpr std::size_t kPartSize = 0x1000;

// The output port at &00-&3F.
constexpr std::uint8_t kTapeOutHigh = 0x03;
constexpr std::uint8_t kTapeStopped = 0x04;
constexpr std::uint8_t kUpperPage = 0x08;
constexpr std::uint8_t kSpeaker = 0x10;
constexpr std::uint8_t kStickClock = 0x40;
constexpr std::uint8_t kFrameInterrupt = 0x80;
// The input port at &00-&3F.
constexpr std::uint8_t kKeyDown = 0x01;
constexpr std::uint8_t kResetDown = 0x02;
constexpr std::uint8_t kTapeIn = 0x04;
constexpr std::uint8_t kBlanking = 0x20;
constexpr std::uint8_t kOpenInputs = 0xD8; // nothing on the printer's and the serial input: high
// The serial bus on the B series, read at &40-&7F: a one is a high line. The ROMs of these machines write it at
// &80-&BF, where a one pulls a line low; the hardware description of 1984 still has both at &40.
constexpr std::uint8_t kFirstStickLine = 0x01;
constexpr std::uint8_t kAttention = 0x02;
constexpr std::uint8_t kSecondStickLine = 0x04;
constexpr std::uint8_t kServiceOut = 0x04;
constexpr std::uint8_t kServiceIn = 0x08;
constexpr std::uint8_t kSerialData = 0x10;
constexpr std::uint8_t kSerialClock = 0x20;

constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kBlack = 0xFF000000u;

// The tape amplifier's averages follow the signal within five or six bits.
constexpr std::int64_t kTapeSettles = kClockHz / 1000 * 6;

// How long a 1541 takes to start up, and more.
constexpr std::int64_t kDriveStart = std::int64_t{kClockHz} * 3;

// A program put straight into memory waits until BASIC is up.
constexpr int kProgramWaitFrames = 150;

// The ROM's waits for an edge of the tape. C holds the input's mask, and the timed ones count their passes.
// The C-64's ROM has the same loops with port 0 for &1F.
constexpr std::array<std::uint8_t, 5> kWaitHigh = {0xDB, 0x1F, 0xA1, 0x28, 0xFB};
constexpr std::array<std::uint8_t, 6> kWaitChangeE = {0xDB, 0x1F, 0xAB, 0xA1, 0x28, 0xFA};
constexpr std::array<std::uint8_t, 7> kTimeChangeE = {0xDB, 0x1F, 0x04, 0xAB, 0xA1, 0x20, 0xF9};
constexpr std::array<std::uint8_t, 5> kWaitChangeD = {0xDB, 0x1F, 0xAA, 0xA1, 0xCA};
constexpr std::array<std::uint8_t, 6> kTimeFirstHalf = {0xDB, 0x1F, 0x04, 0xAB, 0xA1, 0xC2};
constexpr std::array<std::uint8_t, 6> kTimeSecondHalf = {0xDB, 0x1F, 0x04, 0xAB, 0xA1, 0xCA};
constexpr std::array<std::uint8_t, 6> kTimeByE = {0xDB, 0x1F, 0x1C, 0xAA, 0xA1, 0xC2};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

// One file of ROM or four of 4K each.
struct ModelInfo {
  const char* id;
  std::size_t ram;
  bool keys;   // a B series machine: moving keys and the serial bus
  bool colour; // the C-64's 256 lines and its adapter
  std::vector<const char*> firmware;
};
const std::vector<ModelInfo>& models() {
  static const std::vector<ModelInfo> kModels = {
      {"a-32", 0x4000, false, false, {"primo.a32_1", "primo.a32_2", "primo.a32_3", "primo.a32_4"}},
      {"a-48", 0x8000, false, false, {"primo.a48_1", "primo.a32_2", "primo.a32_3", "primo.a48_4"}},
      {"a-64", 0xC000, false, false, {"primo.a64_1", "primo.a32_2", "primo.a32_3", "primo.a48_4"}},
      {"b-32", 0x4000, true, false, {"primo.b32"}},
      {"b-48", 0x8000, true, false, {"primo.b48"}},
      {"b-64", 0xC000, true, false, {"primo.b64"}},
      {"c-64", 0xC000, true, true, {"primo.c64_1", "primo.c64_2", "primo.c64_3", "primo.c64_4"}},
  };
  return kModels;
}
constexpr const char* kDiskRom = "primo.b64cdos";
constexpr const char* kDiskModel = "b-64";

const ModelInfo& find_model(const std::string& id) {
  for (const ModelInfo& model : models()) {
    if (model.id == id) {
      return model;
    }
  }
  throw std::runtime_error("Primo: no such model: " + id);
}

primo::KeyboardKind keyboard_kind(const ModelInfo& model) {
  if (!model.keys) {
    return primo::KeyboardKind::TouchPlate;
  }
  return model.colour ? primo::KeyboardKind::ColourKeys : primo::KeyboardKind::Keys;
}

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  return primo::tape_blocks(primo::read_tape_files(image, name));
}

class Primo;

struct Link {
  Primo* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

template <std::size_t kSize>
constexpr std::array<std::uint8_t, kSize> at_port_0(std::array<std::uint8_t, kSize> loop) {
  loop[1] = 0x00;
  return loop;
}
constexpr auto kWaitHigh0 = at_port_0(kWaitHigh);
constexpr auto kWaitChangeE0 = at_port_0(kWaitChangeE);
constexpr auto kTimeChangeE0 = at_port_0(kTimeChangeE);
constexpr auto kWaitChangeD0 = at_port_0(kWaitChangeD);
constexpr auto kTimeFirstHalf0 = at_port_0(kTimeFirstHalf);
constexpr auto kTimeSecondHalf0 = at_port_0(kTimeSecondHalf);
constexpr auto kTimeByE0 = at_port_0(kTimeByE);

constexpr std::array<Z80TapeSkip::PollLoop, 14> kPollLoops = {{{kWaitHigh, 11 + 4 + 12, 3},
                                                               {kWaitChangeE, 11 + 4 + 4 + 12, 4},
                                                               {kTimeChangeE, 11 + 4 + 4 + 4 + 12, 5, Cpu::B},
                                                               {kWaitChangeD, 11 + 4 + 4 + 10, 4, -1, true},
                                                               {kTimeFirstHalf, 11 + 4 + 4 + 4 + 10, 5, Cpu::B, true},
                                                               {kTimeSecondHalf, 11 + 4 + 4 + 4 + 10, 5, Cpu::B, true},
                                                               {kTimeByE, 11 + 4 + 4 + 4 + 10, 5, Cpu::E, true},
                                                               {kWaitHigh0, 11 + 4 + 12, 3},
                                                               {kWaitChangeE0, 11 + 4 + 4 + 12, 4},
                                                               {kTimeChangeE0, 11 + 4 + 4 + 4 + 12, 5, Cpu::B},
                                                               {kWaitChangeD0, 11 + 4 + 4 + 10, 4, -1, true},
                                                               {kTimeFirstHalf0, 11 + 4 + 4 + 4 + 10, 5, Cpu::B, true},
                                                               {kTimeSecondHalf0, 11 + 4 + 4 + 4 + 10, 5, Cpu::B, true},
                                                               {kTimeByE0, 11 + 4 + 4 + 4 + 10, 5, Cpu::E, true}}};

class Primo final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Primo(const CoreCreateParams& params)
      : MachineBase("Microkey Primo", kClockHz, kFrameClocks),
        model_(find_model(params.sync_settings.get_string("model"))),
        shape_(model_.colour ? kTallPicture : kSmallPicture),
        cycle_(params.sync_settings.get_bool("fast") ? kFastCycle : kNormalCycle), cpu_(Link{this}),
        keyboard_(controller_, keyboard_kind(model_)), cassette_({"ptp", "pri"}, read_tape, clock_, kClockHz),
        program_slot_(
            {"program", "Program or snapshot (straight into memory)", {"pss", "pp"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) {
              static_cast<void>(devices::read_primo_program(image));
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              set_program(image, restored);
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    load_rom(params);
    ram_.resize(model_.ram);
    remote_ = sync.get_bool("remote");
    accelerate_ = sync.get_bool("accelerate");
    sticks_fitted_ = model_.keys && sync.get_bool("joysticks");
    if (sticks_fitted_) {
      sticks_.add_buttons(controller_);
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();

    cassette_.set_slot_number(bay_.attach(cassette_));
    if (model_.keys) {
      fit_drive(params);
    }
    bay_.attach(program_slot_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    if (drive_) {
      offer<DriveActivity>(*drive_);
      offer<DiskInfo>(*drive_);
      offer<DriveLight>(*drive_);
    } else {
      offer<DriveLight>(cassette_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    if (sticks_fitted_) {
      sticks_.sample(input);
    }
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }

    next_cell_ = 0;
    update_interrupt();
    while (frame_cycle_ < kFrameClocks) {
      run_cycle();
    }
    draw_until(kFrameClocks);
    if (drive_) {
      drive_->catch_up(clock_);
    }
    if (model_.colour) {
      adapter_.next_frame(picture_);
    }
    compose();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    show_colour_ = settings.get_bool("colour");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("primo", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("picture", std::span(picture_));
      archive.sync("output", output_);
      archive.sync("serial_out", serial_out_);
      archive.sync("tape_read_at", tape_read_at_);
      archive.sync("tape_low_since", tape_low_since_);
      archive.sync("waits", waits_);
      archive.sync("waited", waited_);
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      sticks_.sync_state(archive);
      adapter_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      program_slot_.sync_state(archive);
      if (drive_) {
        drive_->sync_state(archive);
      }
      if (archive.is_reading()) {
        compose();
      }
    });
  }

private:
  // ---- what is fitted ----
  void load_rom(const CoreCreateParams& params) {
    std::vector<const char*> files = model_.firmware;
    if (std::string_view(model_.id) == kDiskModel && params.sync_settings.get_bool("cdos")) {
      files = {kDiskRom};
    }
    const std::size_t size = files.size() == 1 ? kBank : kPartSize;
    for (const char* id : files) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(std::string("The Primo needs its ROM (") + id + "): see the firmware manager.");
      }
      rom_.insert(rom_.end(), data->begin(), data->end());
    }
  }

  void fit_drive(const CoreCreateParams& params) {
    const std::string choice = params.sync_settings.get_string("drive");
    if (choice == "none") {
      return;
    }
    auto rom = CbmDrive::find_rom("primo", params.firmware);
    if (rom) {
      drive_ = std::make_unique<CbmDrive>(std::move(*rom), kClockHz);
      // It was switched on first: the C-64 looks for a disk at once, and a drive still starting up would hold the bus.
      clock_ = kDriveStart;
      drive_->catch_up(clock_);
      started_at_ = clock_;
      bay_.attach(*drive_);
    } else if (choice != "auto") {
      throw std::runtime_error("The Commodore 1541's DOS ROM is missing (primo.1541ii, or primo.1541.c000 and "
                               "primo.1541.e000): see the firmware manager, or choose no disk drive.");
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    program_wait_ = program_ ? kProgramWaitFrames : 0;
    cpu_.ResetLine();
    cpu_.FlagI = false;
    waits_ = 0;
    waited_ = false;
    adapter_.power_on();
    // The disk drive has a switch of its own and stays on.
    write_serial_bus(0);
    write_output(0);
  }
  // The button is an input like a key's: the ROM reads it in the frame interrupt and starts BASIC anew.
  void reset_line() override {}

  // ---- the CPU's clock ----
  void run_cycle() {
    if (waits_ == 0 && !waited_) {
      waits_ = memory_waits();
      waited_ = waits_ > 0;
    }
    if (waits_ > 0) {
      --waits_;
    } else {
      waited_ = false;
      cpu_.ExecuteOne();
    }
    const bool blank = blanking();
    advance_clock(cycle_);
    if (blank && !blanking()) {
      update_interrupt();
    }
  }

  [[nodiscard]] bool blanking() const { return frame_cycle_ < shape_.blank_lines * kLineClocks; }

  [[nodiscard]] int memory_waits() const {
    if (blanking()) {
      return 0;
    }
    const int request_time = frame_cycle_ % kLineClocks + cycle_ / 2 - kFetchStart;
    if (request_time < 0 || request_time >= kColumns * kCellClocks) {
      return 0;
    }
    const int into_fetch = request_time % kCellClocks;
    if (into_fetch == 0 || into_fetch >= kFetchLength) {
      return 0;
    }
    // the address's high byte, in the first cycle of a memory access
    const auto request = cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)];
    if (request == 0 || request >= cpu_.Regs.size() ||
        !shared_at(static_cast<std::uint16_t>(cpu_.Regs[request] << 8))) {
      return 0;
    }
    const int late = kFetchLength - into_fetch + kStrobeDelay - cycle_;
    return late > 0 ? (late + cycle_ - 1) / cycle_ : 0;
  }

  void update_interrupt() { cpu_.SetNonMaskableInterrupt(blanking() && (output_ & kFrameInterrupt) != 0); }

  void instruction_start(std::uint16_t pc) {
    const bool playing = cassette_.playing();
    if (accelerate_ && playing) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, cycle_}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
    // the tape's input and the serial bus's service request share the interrupt line, both active low
    cpu_.FlagI = cpu_.IFF1() && ((playing && !tape_input()) || (serial_out_ & kServiceOut) != 0);
  }

  // ---- memory ----
  static constexpr std::size_t kNowhere = SIZE_MAX;
  [[nodiscard]] std::size_t ram_offset(std::uint16_t address) const {
    if (address >= 0xC000) {
      return ram_.size() - kBank + (address & (kBank - 1));
    }
    const std::size_t offset = static_cast<std::size_t>(address) - kRamBase;
    return address >= kRamBase && offset < ram_.size() ? offset : kNowhere;
  }
  [[nodiscard]] bool shared_at(std::uint16_t address) const {
    const std::size_t offset = ram_offset(address);
    return offset != kNowhere && offset >= ram_.size() - kBank;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamBase) {
      return rom_[address];
    }
    const std::size_t offset = ram_offset(address);
    return offset != kNowhere ? ram_[offset] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::size_t offset = ram_offset(address);
    if (offset != kNowhere) {
      ram_[offset] = value;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (shared_at(address)) {
      draw_until(frame_cycle_);
    }
    poke(address, value);
  }

  // ---- ports: A6 and A7 choose one ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 6) {
    case 0:
      return read_inputs(port & 0x3F);
    case 1:
      return model_.keys ? read_serial_bus() : 0xFF;
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 6) {
    case 0:
      write_output(value);
      break;
    case 2:
      if (model_.keys) {
        write_serial_bus(value);
      }
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_inputs(int key) {
    polled_ = true;
    const bool tape = tape_input();
    return static_cast<std::uint8_t>(kOpenInputs | (keyboard_.down(key) ? kKeyDown : 0) |
                                     (reset_held_ ? kResetDown : 0) | (tape ? kTapeIn : 0) |
                                     (blanking() ? kBlanking : 0));
  }

  // The amplifier compares the tape's signal with its own average, set a little lower, so that silence reads high.
  [[nodiscard]] bool tape_input() {
    const bool signal = !cassette_.playing() || cassette_.ear();
    tape_skip_.seen(signal);
    if (signal || clock_ - tape_read_at_ > kTapeSettles) {
      tape_low_since_ = clock_;
    }
    tape_read_at_ = clock_;
    return signal || clock_ - tape_low_since_ > kTapeSettles;
  }

  void write_output(std::uint8_t value) {
    draw_until(frame_cycle_);
    output_ = value;
    beeper_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
    if ((value & kTapeOutHigh) == kTapeOutHigh || (value & kTapeOutHigh) == 0) {
      const bool high = (value & kTapeOutHigh) != 0;
      cassette_.output(high);
      tape_sound_.set_level(synth_, sound_time(), high);
    }
    if (remote_) {
      cassette_.motor((value & kTapeStopped) == 0);
    }
    if (sticks_fitted_) {
      sticks_.clock((value & kStickClock) != 0, clock_);
    }
    update_interrupt();
  }

  [[nodiscard]] std::uint8_t read_serial_bus() {
    polled_ = polled_ || sticks_fitted_;
    bool clock = (serial_out_ & kSerialClock) == 0;
    bool data = (serial_out_ & kSerialData) == 0;
    if (drive_) {
      drive_->catch_up(clock_);
      clock = clock && !drive_->pulls_clock();
      data = data && !drive_->pulls_data();
    }
    const bool first = !sticks_fitted_ || sticks_.line(0, clock_);
    const bool second = !sticks_fitted_ || sticks_.line(1, clock_);
    return static_cast<std::uint8_t>(
        0xC0 | (clock ? kSerialClock : 0) | (data ? kSerialData : 0) |
        ((serial_out_ & kServiceOut) == 0 ? kServiceIn : 0) | (second ? kSecondStickLine : 0) |
        ((serial_out_ & kAttention) == 0 ? kAttention : 0) | (first ? kFirstStickLine : 0));
  }
  void write_serial_bus(std::uint8_t value) {
    serial_out_ = value;
    if (drive_) {
      drive_->catch_up(clock_);
      drive_->drive_bus({(value & kAttention) != 0, (value & kSerialClock) != 0, (value & kSerialData) != 0});
    }
  }

  // ---- the picture ----
  // Takes every byte the picture fetches before `clock`.
  void draw_until(int clock) {
    const std::size_t base =
        ram_.size() - kBank + shape_.base + ((output_ & kUpperPage) != 0 ? kPageSize : std::size_t{0});
    while (next_cell_ < shape_.lines * kColumns) {
      const int line = shape_.blank_lines + next_cell_ / kColumns;
      if (line * kLineClocks + (next_cell_ % kColumns) * kCellClocks + kFetchStart >= clock) {
        return;
      }
      picture_[static_cast<std::size_t>(next_cell_)] = ram_[base + static_cast<std::size_t>(next_cell_)];
      ++next_cell_;
    }
  }

  void compose() {
    if (model_.colour && show_colour_) {
      compose_colour();
      return;
    }
    framebuffer_.fill(kBlack);
    for (int line = 0; line < shape_.lines; ++line) {
      std::uint32_t* dots = visible_line(shape_.top_border + line) + kLeftBorder;
      for (int dot = 0; dot < kPictureDots; ++dot) {
        const std::uint8_t cell = picture_[static_cast<std::size_t>(line * kColumns + dot / 8)];
        dots[dot] = ((cell << (dot % 8)) & 0x80) != 0 ? kWhite : kBlack;
      }
    }
  }
  void compose_colour() {
    const std::uint32_t margin = adapter_.margin(picture_);
    for (int line = 0; line < kVisibleLines; ++line) {
      std::uint32_t* dots = visible_line(line);
      const bool shown = line < primo::ColourAdapter::kRows + primo::ColourAdapter::kBottomMargin;
      std::fill(dots, dots + kVisibleDots, shown ? margin : kBlack);
      if (line < primo::ColourAdapter::kRows) {
        adapter_.draw_row(picture_, line, dots + kLeftBorder);
      }
    }
  }
  [[nodiscard]] std::uint32_t* visible_line(int line) {
    return framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleDots;
  }

  // ---- a program put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_wait_ = 0;
      return;
    }
    program_ = devices::read_primo_program(image);
    if (!restored) {
      program_wait_ =
          static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - (clock_ - started_at_) / kFrameClocks));
    }
  }

  void load_program() {
    if (!program_) {
      return;
    }
    for (std::size_t index = 0; index < program_->data.size(); ++index) {
      poke(static_cast<std::uint16_t>(program_->load + index), program_->data[index]);
    }
    const std::uint16_t stack = cpu_.reg16(Cpu::SPl, Cpu::SPh);
    cpu_.ResetLine();
    cpu_.DiscardResetSequence();
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, stack);
    if (program_->snapshot) {
      restore(*program_->snapshot);
    }
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, program_->start);
  }
  void restore(const devices::PrimoRegisters& registers) {
    cpu_.set_reg16(Cpu::C, Cpu::B, registers.main[0]);
    cpu_.set_reg16(Cpu::E, Cpu::D, registers.main[1]);
    cpu_.set_reg16(Cpu::L, Cpu::H, registers.main[2]);
    cpu_.set_reg16(Cpu::F, Cpu::A, registers.main[3]);
    cpu_.set_reg16(Cpu::C_s, Cpu::B_s, registers.shadow[0]);
    cpu_.set_reg16(Cpu::E_s, Cpu::D_s, registers.shadow[1]);
    cpu_.set_reg16(Cpu::L_s, Cpu::H_s, registers.shadow[2]);
    cpu_.set_reg16(Cpu::F_s, Cpu::A_s, registers.shadow[3]);
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, registers.sp);
    cpu_.set_reg16(Cpu::Ixl, Cpu::Ixh, registers.ix);
    cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, registers.iy);
    cpu_.Regs[Cpu::I] = registers.i;
    cpu_.Regs[Cpu::R] = registers.r;
    write_output(registers.port);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {model_.keys ? "primo-b" : "primo-a"}; }

  const ModelInfo& model_;
  const Picture& shape_;
  const int cycle_; // clocks in one cycle of the CPU
  Cpu cpu_;
  primo::Keyboard keyboard_;
  Cassette cassette_;
  std::unique_ptr<CbmDrive> drive_;
  ImageSlot program_slot_;
  SlotBay bay_;
  primo::Joysticks sticks_;
  primo::ColourAdapter adapter_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, primo::ColourAdapter::kPictureSize> picture_{}; // as the picture fetched it this frame
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> framebuffer_ = [] {
    std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> black{};
    black.fill(kBlack);
    return black;
  }();
  int next_cell_ = 0; // the next byte the picture fetches

  std::uint8_t output_ = 0;
  std::uint8_t serial_out_ = 0;
  std::int64_t tape_read_at_ = 0;
  std::int64_t tape_low_since_ = 0;
  std::int64_t started_at_ = 0; // the clock when the machine was switched on
  int waits_ = 0;               // cycles the memory access about to begin has yet to wait
  bool waited_ = false;         // and it has waited
  bool remote_ = true;
  bool accelerate_ = true;
  bool sticks_fitted_ = false;
  bool show_colour_ = true;

  std::optional<devices::PrimoProgram> program_;
  int program_wait_ = 0; // frames until it goes into memory

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class PrimoFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"primo",
                                "",
                                "Primo",
                                "Microkey Primo",
                                "Vitrine contributors",
                                "The Primo, a Hungarian home computer: a Z80 with BASIC, a 256x192 picture and, on the "
                                "first models, a keyboard without moving keys.",
                                "Microkey",
                                1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "U880 or Zilog Z80, 2.5 MHz", "discrete logic, 256x192 bitmap", "beeper", "48K", "cassette"},
        {"a-32|b-32", "", "", "", "16K", ""},
        {"a-48|b-48", "", "", "", "32K", ""},
        {"b-32|b-48|b-64|c-64", "", "", "", "", "cassette, floppy disk (Commodore 1541)"},
        {"c-64", "", "discrete logic, 256x256 bitmap with a colour adapter", "", "", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The A series of 1984 has a touch plate for a keyboard, the B series of 1986 keys and a serial bus; "
          "the number is the ROM and RAM together.",
          "b-64",
          {{"a-32", "Primo A-32"},
           {"a-48", "Primo A-48"},
           {"a-64", "Primo A-64"},
           {"b-32", "Primo B-32"},
           {"b-48", "Primo B-48"},
           {"b-64", "Primo B-64"},
           {"c-64", "Colour Primo C-64"}});
      schema.add_bool("fast", "3.75 MHz",
                      "The CPU at 3.75 MHz, which the board allows for, instead of 2.5 MHz. BASIC's tape routines then "
                      "run at another speed.",
                      false);
      schema.add_enum(
          "drive", "Disk drive (B series)", "A Commodore 1541 on the serial bus as device 8, when its ROM is found.",
          "auto", {{"auto", "Commodore 1541, when its ROM is found"}, {"1541", "Commodore 1541"}, {"none", "None"}});
      schema.add_bool("cdos", "CDOS in ROM (B-64)",
                      "The ROM with CDOS for the disk drive: hold BRK and press Reset to start from a disk.", false);
      schema.add_bool("joysticks", "Joysticks (B series)", "The adapter for two joysticks on the serial socket.", true);
      schema.add_bool("remote", "The machine starts and stops the tape",
                      "The recorder's remote control is plugged in. Off, a tape runs while Play is down.", true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The speaker.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      schema.add_bool(
          "colour", "Colour adapter (C-64)",
          "The box between the machine and the television that gives the picture its colours. Off shows what "
          "the machine itself sends.",
          true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      struct File {
        const char* id;
        const char* label;
        std::uint64_t size;
        const char* sha1;
      };
      constexpr std::array<File, 15> kFiles = {{
          {"primo.b64", "Primo B-64 ROM", kBank, "a77e42e97402e601b78ab3751eac1e85d0bbb4a0"},
          {"primo.b64cdos", "Primo B-64 ROM with CDOS", kBank, "c090c3430cdf19eed8363377b981e1c21a4ed169"},
          {"primo.b48", "Primo B-48 ROM", kBank, "ab9413aa9d7749d30a486da00bc8c6d178a2172c"},
          {"primo.b32", "Primo B-32 ROM", kBank, "b74961dba008a1a6f15a22ddbd1b89acd7e286c2"},
          {"primo.a32_1", "Primo A-32 ROM, part 1", kPartSize, "bf6e41b6b36a2556a50065e9acfd8cd57968f039"},
          {"primo.a48_1", "Primo A-48 ROM, part 1", kPartSize, "f2fd6fac4f9bc57c646efe40281758bb7c3f56e1"},
          {"primo.a64_1", "Primo A-64 ROM, part 1", kPartSize, "e9ce16f90d9a799a26a9cef09d9ee6a6d7749484"},
          {"primo.a32_2", "Primo A ROM, part 2", kPartSize, "df75bd7774969cabb062e50da6004f2efbde489e"},
          {"primo.a32_3", "Primo A ROM, part 3", kPartSize, "743c76121f5b9e1eab35c8c00797311f58da5243"},
          {"primo.a32_4", "Primo A-32 ROM, part 4", kPartSize, "9ae1c06531edf20c14ba47e78c0747dd2a92612a"},
          {"primo.a48_4", "Primo A-48 and A-64 ROM, part 4", kPartSize, "4a98ff7502f1236445250d6b4e1c34850734350e"},
          {"primo.c64_1", "Primo C-64 ROM, part 1", kPartSize, "af5c73f6d0f7a987c4f082a5cb69e3f016127d57"},
          {"primo.c64_2", "Primo C-64 ROM, part 2", kPartSize, "589dbdb7c43ca7ca29ed1e56e080adf8c069e407"},
          {"primo.c64_3", "Primo C-64 ROM, part 3", kPartSize, "b547fd270d3413400bc800f5b7ea9153b7a59bff"},
          {"primo.c64_4", "Primo C-64 ROM, part 4", kPartSize, "792cc71d8f89eb447f94aded5afc70d626a26030"},
      }};
      std::vector<FirmwareRequirement> list;
      for (const File& file : kFiles) {
        list.push_back({file.id, file.label, list.empty(), {{file.sha1, file.size, file.label}}});
      }
      for (FirmwareRequirement& requirement : CbmDrive::firmware("primo")) {
        list.push_back(std::move(requirement));
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = primo::Keyboard::bindings();
    bindings.merge(primo::Joysticks::bindings());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Primo>(params);
  }
};

} // namespace

const emu::CoreFactory& primo_factory() {
  static const PrimoFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
