// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CCE MC-1000, sold in Brazil from 1985: the GEM 1000, a design of GEM International in Hong Kong. A Z80 with BASIC
// in ROM, an MC6847 with 6K of video RAM, an AY-3-8910 that also reads the keyboard and the tape, and 16K of RAM.
//
//   &0000  RAM, 16K. After a reset the ROM is at &0000 until the CPU first runs code at &C000 or above.
//   &4000  RAM of the expansion, to &BFFF
//   &8000  the video RAM, 6K, over the expansion's while bit 0 of port &80 is clear
//   &C000  ROM, 16K
//
// Written from the machine's ROM and from MAME's driver, as behaviour (src/mame/cce/mc1000.cpp, BSD-3-Clause, Curt
// Coder). See docs/mc1000.md.

#include "cores/mc1000/mc1000.h"

#include "cores/mc1000/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/vdg_screen.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// One crystal, the television's: four ticks of the picture's clock a T-state.
constexpr int kClockHz = 14'318'180;
constexpr int kCpuTicks = 4;
constexpr int kSoundHz = 1'789'772;
constexpr int kFrameTicks = 262 * 912;

// The interrupt comes from a 555 on its own: 0.693 x 391 kohm x 10 nF between pulses of 0.693 x 1 kohm x 10 nF.
constexpr int kTimerPeriod = 38'896;
constexpr int kTimerPulse = 99;

constexpr std::size_t kRomPart = 0x2000;
constexpr std::size_t kRomSize = 2 * kRomPart;
constexpr std::size_t kVideoSize = 0x1800;
constexpr std::uint16_t kRomBase = 0xC000;
constexpr std::uint16_t kVideoBase = 0x8000;
constexpr std::uint16_t kExpansionBase = 0x4000;

// Port &80.
constexpr std::uint8_t kVideoRamOut = 0x01;
constexpr std::uint8_t kModeCss = 0x02;
constexpr std::uint8_t kModeOwnPattern = 0x20;
constexpr std::uint8_t kModeSemigraphics = 0x40;
constexpr std::uint8_t kModeGraphics = 0x80;

constexpr int kPortA = 14;
constexpr std::size_t kKeyLines = 8;
constexpr std::uint8_t kKeyColumns = 0x3F;
constexpr std::uint8_t kTape = 0x80; // on both ports of the AY

// The ROM's waits for the tape (&C13E, &C144 and &C14A), the last of which measures a pulse in D.
constexpr std::array<std::uint8_t, 4> kWaitHigh = {0xDB, 0x40, 0x07, 0xDA};
constexpr std::array<std::uint8_t, 4> kWaitLow = {0xDB, 0x40, 0x07, 0xD2};
constexpr std::array<std::uint8_t, 5> kMeasure = {0x14, 0xDB, 0x40, 0x07, 0xDA};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
};
constexpr std::array<Rom, 2> kRoms = {
    {{"mc1000.ic17", "MC-1000 ROM, &C000", "9480270e67a5db2e7de8bc5c8b9e0bb210d4142b"},
     {"mc1000.ic12", "MC-1000 ROM, &E000", "fd766f5ea4481ef7fd4df92cf7d8397cc2b5a6c4"}}};

// The joysticks are wired across keys.
struct StickContact {
  const char* control;
  const char* host;
  int line;
  int bit;
};
constexpr std::array<StickContact, 10> kStick = {{{"P1 Up", "Pad1 Up", 1, 1},
                                                  {"P1 Down", "Pad1 Down", 1, 2},
                                                  {"P1 Left", "Pad1 Left", 1, 3},
                                                  {"P1 Right", "Pad1 Right", 1, 4},
                                                  {"P1 Fire", "Pad1 A", 1, 5},
                                                  {"P2 Up", "Pad2 Up", 0, 1},
                                                  {"P2 Down", "Pad2 Down", 0, 2},
                                                  {"P2 Left", "Pad2 Left", 0, 3},
                                                  {"P2 Right", "Pad2 Right", 0, 4},
                                                  {"P2 Fire", "Pad2 A", 0, 0}}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::mc1000_tape_blocks(image);
}

class Mc1000;

struct Link {
  Mc1000* machine_;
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

constexpr std::array<Z80TapeSkip::PollLoop, 3> kPollLoops = {{{kWaitHigh, 11 + 4 + 10, 3, -1, true},
                                                              {kWaitLow, 11 + 4 + 10, 3, -1, true},
                                                              {kMeasure, 4 + 11 + 4 + 10, 4, Cpu::D, true, 1, 1}}};

class Mc1000 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class VdgScreen<Mc1000>;

public:
  explicit Mc1000(const CoreCreateParams& params)
      : MachineBase("CCE MC-1000", kClockHz, kFrameTicks), cpu_(Link{this}), screen_(*this),
        keyboard_(controller_, mc1000::keyboard_rows()), cassette_({"cas"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    ram_.resize(sync.get_string("ram") == "16k" ? kExpansionBase : kRomBase);
    video_.resize(kVideoSize);
    load_rom(params);
    for (const StickContact& contact : kStick) {
      stick_buttons_.push_back(controller_.add_button(contact.control, "Joysticks"));
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kSoundHz, kClockHz, kFrameTicks);
    sound_.port_a_input = [] { return std::uint8_t{0xFF}; };
    sound_.port_b_input = [this] { return read_keys(); };

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(std::span<std::uint8_t>(video_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    stick_lines_ = {};
    for (std::size_t index = 0; index < kStick.size(); ++index) {
      if (input.pressed(stick_buttons_[index])) {
        auto& line = stick_lines_[static_cast<std::size_t>(kStick[index].line)];
        line = static_cast<std::uint8_t>(line | (1 << kStick[index].bit));
      }
    }
    while (frame_cycle_ < kFrameTicks) {
      cpu_.FlagI = timer_ >= kTimerPeriod - kTimerPulse;
      cpu_.ExecuteOne();
      advance_clock(kCpuTicks);
      timer_ += kCpuTicks;
      if (timer_ >= kTimerPeriod) {
        timer_ -= kTimerPeriod;
      }
      screen_.run_to(clock_);
    }
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return screen_.video(); }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("mc1000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync("timer", timer_);
      archive.sync("rom_low", rom_low_);
      archive.sync("mode", mode_);
      cpu_.sync_state(archive);
      screen_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  void load_rom(const CoreCreateParams& params) {
    for (const Rom& rom : kRoms) {
      const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
      if (!data || data->size() != kRomPart) {
        throw std::runtime_error(std::string("The MC-1000 needs its ROM (") + rom.id + "): see the firmware manager.");
      }
      rom_.insert(rom_.end(), data->begin(), data->end());
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.assign(ram_.size(), 0);
    video_.assign(kVideoSize, 0);
    screen_.power_on(clock_ - frame_cycle_);
    timer_ = 0;
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    rom_low_ = true;
    sound_.update(synth_, static_cast<int>(sound_time()));
    sound_.reset();
    write_mode(0);
  }

  // ---- the CPU ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCpuTicks}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  [[nodiscard]] bool video_at(std::uint16_t address) const {
    return address >= kVideoBase && address < kVideoBase + kVideoSize && (mode_ & kVideoRamOut) == 0;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    if (rom_low_ && address < kRomPart) {
      return rom_[address];
    }
    if (video_at(address)) {
      return video_[address - kVideoBase];
    }
    return address < ram_.size() ? ram_[address] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (video_at(address)) {
      video_[address - kVideoBase] = value;
    } else if (address < ram_.size()) {
      ram_[address] = value;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (video_at(address)) {
      screen_.touch(clock_);
    }
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kPrinterReady = 0xFE;
    switch (port) {
    case 0x04:
      return kPrinterReady;
    case 0x40:
      return static_cast<std::uint8_t>(sound_.read());
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port) {
    case 0x04: // any write is the strobe
      printer_.strobe(true);
      printer_.strobe(false);
      break;
    case 0x05:
      printer_.data(value);
      break;
    case 0x20:
      sound_.select_register(value & 0x0F);
      break;
    case 0x60:
      sound_.update(synth_, static_cast<int>(sound_time()));
      sound_.write(value);
      if (sound_.selected_register() == kPortA) {
        const bool level = (value & kTape) == 0;
        cassette_.output(level);
        tape_sound_.set_level(synth_, sound_time(), level);
      }
      break;
    case 0x80:
      write_mode(value);
      break;
    default:
      break;
    }
  }

  void write_mode(std::uint8_t value) {
    screen_.touch(clock_);
    mode_ = value;
    screen_.set_mode((value & kModeGraphics) != 0, (value >> 2) & 7u, (value & kModeCss) != 0, clock_);
  }

  // Port B: the keys on the lines port A holds low, SHIFT, and CTRL with the tape over it.
  [[nodiscard]] std::uint8_t read_keys() {
    polled_ = true;
    const int lines = sound_.registers()[static_cast<std::size_t>(kPortA)];
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < kKeyLines; ++line) {
      if (((lines >> line) & 1) == 0) {
        down |= keyboard_.line(line) | (line < stick_lines_.size() ? stick_lines_[line] : 0u);
      }
    }
    down = (down & kKeyColumns) | keyboard_.line(static_cast<std::size_t>(mc1000::kModifierLine));
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    if (tape) {
      down |= kTape;
    }
    return static_cast<std::uint8_t>(~down & 0xFF);
  }

  // ---- VdgScreen's host ----
  [[nodiscard]] std::uint16_t vdg_data(unsigned address, unsigned /*row*/) const {
    const std::uint8_t value = video_[address % kVideoSize];
    return static_cast<std::uint16_t>(value | ((value & 0x80) != 0 ? 0x100 : 0) |
                                      ((mode_ & kModeSemigraphics) != 0 ? 0x200 : 0) |
                                      ((mode_ & kModeOwnPattern) != 0 ? 0x400 : 0));
  }
  void vdg_field_sync(bool /*level*/) {}

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"mc1000"}; }

  Cpu cpu_;
  VdgScreen<Mc1000> screen_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Ay3891x sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_; // from &0000, with the room under the video RAM
  std::vector<std::uint8_t> video_;
  std::vector<std::size_t> stick_buttons_;
  std::array<std::uint8_t, 2> stick_lines_{};
  int timer_ = 0; // since the 555's last pulse ended
  bool rom_low_ = true;
  std::uint8_t mode_ = 0;
  bool accelerate_ = true;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (address < kRomBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) {
  machine_->rom_low_ = machine_->rom_low_ && address < kRomBase;
  machine_->instruction_start(address);
}

class Mc1000Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mc1000",
                                "",
                                "MC-1000",
                                "CCE MC-1000",
                                "Vitrine contributors",
                                "Brazil's CCE MC-1000 and the GEM 1000 it comes from: a Z80 with a BASIC like the "
                                "Apple's, an MC6847 picture and an AY-3-8910.",
                                "CCE",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Motorola MC6847", "AY-3-8910", "16K (48K expanded)", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The same machine with the same ROM under two names.", "mc-1000",
                      {{"mc-1000", "CCE MC-1000"}, {"gem-1000", "GEM 1000"}});
      schema.add_enum("ram", "Memory", "16K in the machine, 48K with its expansion.", "48k",
                      {{"16k", "16K"}, {"48k", "48K"}});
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
      schema.add_int("volume", "Sound volume", "The AY-3-8910.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : kRoms) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, kRomPart, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(mc1000::keyboard_rows());
    for (const StickContact& contact : kStick) {
      bindings[contact.control] = contact.host;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mc1000>(params);
  }
};

} // namespace

const emu::CoreFactory& mc1000_factory() {
  static const Mc1000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
