// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, Robbbert, Manfred Schneider (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/interton/vc4000.cpp (the cartridges' maps, the keys' wiring, the sticks'
// values) Modifications: Copyright (C) 2026 Vitrine contributors. Vitrine's own machine, with the effects register.

// Interton's VC 4000 of 1978, and some thirty consoles of other names with the same parts: a 2650, a 2636 PVI, and
// nothing else, not even memory of their own. The PVI's 37 spare bytes have to do, unless the cartridge has more.
//
//   0000h  cartridge: 2K, 4K or 5.5K; with 4K, its RAM may be at 1000h
//   1800h  the cartridge's RAM, 1K
//   1E80h  written: the sounds and the colours; read: a column of the keypads, by the low four lines
//   1F00h  the PVI
//
// 1680h and 1700h are the same as 1E80h and 1F00h. The FLAG output chooses which way of the sticks the PVI measures.
//
// Radofin's Hobby Module takes the cartridge's place with a monitor at 0000h, 2K of RAM at 0800h, and a tape recorder:
// written at 1DFFh, read as bit 7 of 19BFh.
//
// See docs/vc4000.md.

#include "cores/vc4000/vc4000.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/s2650_debug.h"
#include "cores/shared/slot_bay.h"
#include "cores/vc4000/effects.h"
#include "cores/vc4000/program.h"
#include "cores/vc4000/sticks.h"
#include "devices/cpu/s2650/s2650.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/s2636/s2636.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using devices::S2636;
using vc4000::Effects;
using vc4000::Stick;
using vc4000::stick_bindings;

// A crystal of 8.867238 MHz over two and a half is the PVI's clock, a dot, and the CPU has a quarter of it. The CPU's
// cycles are of three clocks.
constexpr int kClockHz = 3'546'895;
constexpr int kDotsPerClock = 4;
constexpr int kDotsPerCycle = 3 * kDotsPerClock;

constexpr std::uint16_t kAddress = 0x1FFF;
constexpr std::size_t kLargestCartridge = 0x1800;
constexpr std::size_t kRomEnd = 0x1600; // the rest of 6K can't be reached
constexpr std::size_t kPlainRom = 0x1000;
constexpr std::size_t kRamSize = 0x400;

// ---- the Hobby Module ----
constexpr const char* kModuleRom = "vc4000.hobby";
constexpr const char* kModuleSha1 = "43956f8e2a8e59238ed7a50e98aef0c7646730d9";
constexpr std::size_t kModuleHalf = 0x800; // its ROM, and the RAM after it
constexpr std::uint16_t kTapeIn = 0x19BF;
constexpr std::uint16_t kTapeOut = 0x1DFF;
constexpr std::uint16_t kStart = 0x08BE;       // where the monitor keeps the address that its PC key shows
constexpr std::uint16_t kResetsStart = 0x003B; // the instruction with which it has set that to 0900h

// The set shows 52 us of a line, and the PVI fills 51.9 of them. Two rows for each line.
constexpr int kVirtualWidth = 766;

// Black, blue, green, cyan, red, magenta, yellow and white.
constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000u, 0xFF1414E6u, 0xFF14C814u, 0xFF14DCDCu,
                                                   0xFFE61414u, 0xFFE614E6u, 0xFFE6DC14u, 0xFFEBEBEBu};

// ---- the controls ----
constexpr std::size_t kPlayers = vc4000::kPlayers;
constexpr std::size_t kKeyColumns = 8; // from 1E88h up, though the last isn't there
constexpr std::size_t kConsoleColumn = 3;
constexpr std::uint8_t kNoKeys = 0x0F; // the lines that no key is on

struct Cap {
  const char* control;
  const char* label;
  const char* overlay; // what the Hobby Module's card says over it
  int column;
  int bit;
  const char* host;
};

std::vector<MatrixRow> key_rows(bool module) {
  constexpr int kWide = 7; // the first player's three, a gap, and the second's
  static constexpr std::array<std::array<Cap, kWide>, 5> kCaps = {{
      {{{"Select", "SELECT", "SELECT", kConsoleColumn, 7, "Tab, Pad1 Back, Pad2 Back"},
        {"Start", "START", "START", kConsoleColumn, 6, "Return, Pad1 Start, Pad2 Start"},
        {"", "", "", -1, 0, ""},
        {"", "", "", -1, 0, ""},
        {"", "", "", -1, 0, ""},
        {"", "", "", -1, 0, ""},
        {"", "", "", -1, 0, ""}}},
      {{{"P1 1", "1", "RCAS", 0, 7, "Keypad 1, 1, Pad1 X"},
        {"P1 2", "2", "WCAS", 1, 7, "Keypad 2, 2, Space, Pad1 A"},
        {"P1 3", "3", "C", 2, 7, "Keypad 3, 3, Pad1 B"},
        {"", "", "", -1, 0, ""},
        {"P2 1", "1", "D", 4, 7, "Z, Pad2 X"},
        {"P2 2", "2", "E", 5, 7, "X, Pad2 A"},
        {"P2 3", "3", "F", 6, 7, "C, Pad2 B"}}},
      {{{"P1 4", "4", "BP", 0, 6, "Keypad 4, 4"},
        {"P1 5", "5", "REG", 1, 6, "Keypad 5, 5, Pad1 Y"},
        {"P1 6", "6", "8", 2, 6, "Keypad 6, 6"},
        {"", "", "", -1, 0, ""},
        {"P2 4", "4", "9", 4, 6, "A"},
        {"P2 5", "5", "A", 5, 6, "S, Pad2 Y"},
        {"P2 6", "6", "B", 6, 6, "D"}}},
      {{{"P1 7", "7", "PC", 0, 5, "Keypad 7, 7"},
        {"P1 8", "8", "MEM", 1, 5, "Keypad 8, 8"},
        {"P1 9", "9", "4", 2, 5, "Keypad 9, 9"},
        {"", "", "", -1, 0, ""},
        {"P2 7", "7", "5", 4, 5, "Q"},
        {"P2 8", "8", "6", 5, 5, "W"},
        {"P2 9", "9", "7", 6, 5, "E"}}},
      {{{"P1 Enter", "ENTER", "-", 0, 4, "Keypad Enter, Keypad +, Pad1 RB"},
        {"P1 0", "0", "+", 1, 4, "Keypad 0, 0"},
        {"P1 Clear", "CLEAR", "0", 2, 4, "Keypad -, Backspace, Pad1 LB"},
        {"", "", "", -1, 0, ""},
        {"P2 Enter", "ENTER", "1", 4, 4, "V, Pad2 RB"},
        {"P2 0", "0", "2", 5, 4, "F"},
        {"P2 Clear", "CLEAR", "3", 6, 4, "R, Pad2 LB"}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (const Cap& cap : caps) {
      MatrixKey key;
      key.control = cap.control;
      key.label = module ? cap.overlay : cap.label;
      key.line = cap.column;
      key.bit = cap.bit;
      key.host = cap.host;
      row.keys.push_back(key);
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

std::map<std::string, std::string> all_bindings() {
  auto bindings = MatrixKeyboard::bindings(key_rows(false));
  bindings.merge(stick_bindings());
  return bindings;
}

void check_cartridge(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() > kLargestCartridge) {
    throw std::runtime_error("This isn't a cartridge for the VC 4000 and its relatives: they hold 6K at most.");
  }
}

vc4000::Program read_program(std::span<const std::uint8_t> image) {
  const auto program = vc4000::read_tvc(image);
  if (!program || program->address < kModuleHalf || program->address + program->bytes.size() > 2 * kModuleHalf) {
    throw std::runtime_error("This isn't a program for the Hobby Module: a .tvc with its bytes between 0800 and 0FFF.");
  }
  return *program;
}
std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Hobby Module's tapes are WAV or CSW recordings.");
}

class Vc4000;

struct Link {
  Vc4000* machine_;
  void instruction_start(std::uint16_t address, bool interrupt);
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(int /*port*/) { return 0xFF; }
  void write_port(int /*port*/, std::uint8_t /*value*/) {}
  std::uint8_t read_control() { return 0xFF; }
  void write_control(std::uint8_t /*value*/) {}
  std::uint8_t read_data() { return 0xFF; }
  void write_data(std::uint8_t /*value*/) {}
  bool sense();
  void flag_changed(bool level);
  bool interrupt_request();
  std::uint8_t interrupt_vector();
};

class Vc4000 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::S2650<Link>;
  friend Link;

public:
  Vc4000(const CoreCreateParams& params, const std::string& name)
      : MachineBase(name, kClockHz, S2636::kFrameClocks), stays_(params.sync_settings.get_string("sticks") == "stay"),
        keys_(controller_, key_rows(params.sync_settings.get_bool("hobby"))),
        sticks_{Stick(controller_, "P1"), Stick(controller_, "P2")}, link_{this}, cpu_(link_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"bin", "rom"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image, restored);
            }),
        cassette_({}, read_cassette, clock_, kClockHz),
        program_slot_(
            {"program", "Program (straight into memory)", {"tvc"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_program(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              program_.assign(image.begin(), image.end());
              if (!restored) {
                put_program();
              }
            }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    rom_.fill(0xFF);
    picture_.assign(static_cast<std::size_t>(S2636::kWidth) * S2636::kHeight, kColours[0]);
    fit_module(params);
    if (module_) {
      cassette_.add_buttons(controller_);
    }
    add_power_buttons();
    if (module_) {
      cassette_.set_slot_number(bay_.attach(cassette_));
      bay_.attach(program_slot_);
      offer<TapeDeckStatus>(cassette_);
      offer<DriveLight>(cassette_);
      add_domain(module_domain_);
    } else {
      bay_.attach(cartridge_slot_);
    }
    add_domain(pvi_domain_);
    add_domain(bus_);
    add_domain(ram_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    if (module_) {
      cassette_.sample(input);
    }
    for (Stick& stick : sticks_) {
      stick.sample(input, stays_);
    }
    show_sticks();
    while (frame_cycle_ < frame_cycles_) {
      const int clocks = reset_held_ ? 1 : cpu_.step();
      owed_ += clocks * kDotsPerClock;
      run_dots(std::max(owed_, 0));
    }
    const auto dots = pvi_.picture();
    std::ranges::transform(dots, picture_.begin(), [](std::uint8_t colour) { return kColours[colour & 7u]; });
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), S2636::kWidth, S2636::kHeight, S2636::kWidth, kVirtualWidth, 2 * S2636::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 14'000;
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kLoudest / 100;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    if (module_) {
      cassette_.sync_state(archive);
      program_slot_.sync_state(archive);
      archive.section("vc4000_module", 1, [&] { archive.sync_array("ram", std::span(module_ram_)); });
    } else {
      cartridge_slot_.sync_state(archive);
    }
    archive.section("vc4000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("owed", owed_);
      archive.sync("level", level_);
      archive.sync("flag", flag_);
      archive.sync_array("picture", std::span(picture_));
      for (std::size_t player = 0; player < kPlayers; ++player) {
        sticks_[player].sync_state(archive, "stick" + std::to_string(player));
      }
      cpu_.sync_state(archive);
      pvi_.sync_state(archive, "pvi");
      effects_.sync_state(archive);
    });
  }

private:
  // ---- the cartridge, power and reset ----
  void insert(std::span<const std::uint8_t> image, bool restored) {
    rom_.fill(0xFF);
    std::copy(image.begin(), image.end(), rom_.begin());
    rom_end_ = image.size() > kPlainRom ? kRomEnd : kPlainRom;
    if (!restored) {
      power_on();
    }
  }
  void fit_module(const CoreCreateParams& params) {
    if (!params.sync_settings.get_bool("hobby")) {
      return;
    }
    const auto rom = params.firmware ? params.firmware(kModuleRom) : std::nullopt;
    if (!rom || rom->size() != kModuleHalf) {
      throw std::runtime_error("The Hobby Module needs its ROM (vc4000.hobby): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    module_ = true;
  }
  void put_program() {
    if (!program_.empty()) {
      const auto program = read_program(program_);
      std::copy(program.bytes.begin(), program.bytes.end(), module_ram_.begin() + (program.address - kModuleHalf));
      put_start();
    }
  }
  // PC shows where the program starts, and + starts it.
  void put_start() {
    const std::uint16_t start = read_program(program_).start;
    module_ram_[kStart - kModuleHalf] = static_cast<std::uint8_t>(start >> 8);
    module_ram_[kStart + 1 - kModuleHalf] = static_cast<std::uint8_t>(start & 0xFF);
  }
  void power_on() override {
    ram_.fill(0);
    module_ram_.fill(0);
    put_program();
    pvi_.reset();
    effects_.reset();
    pvi_.set_plain(false);
    cpu_.power_on();
    owed_ = 0;
  }
  // The button labelled "Load" on some of them.
  void reset_line() override { cpu_.reset(); }

  // ---- the clock ----
  void run_dots(int dots) {
    owed_ -= dots;
    for (int dot = 0; dot < dots; ++dot) {
      if (pvi_.tick()) {
        advance_clock(dot);
        put_sound();
        advance_clock(-dot);
      }
    }
    advance_clock(dots);
  }
  void put_sound() {
    const int level = effects_.line(pvi_.sound(), pvi_.sound_off()) * amplitude_ / Effects::kLoudest;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }
  // Each access takes a cycle, at whose end the byte is there. What an instruction does besides comes after.
  void bus_cycle() { run_dots(kDotsPerCycle); }

  // ---- the bus ----
  static constexpr bool is_pvi(std::uint16_t address) { return (address & 0x1700) == 0x1700; }
  static constexpr bool is_board(std::uint16_t address) { return (address & 0x1780) == 0x1680; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    address &= kAddress;
    if (is_pvi(address)) {
      return pvi_.peek(static_cast<std::uint8_t>(address & 0xFF));
    }
    if (is_board(address)) {
      return keys_at(address);
    }
    if (module_) {
      return address < kModuleHalf       ? rom_[address]
             : address < 2 * kModuleHalf ? module_ram_[address - kModuleHalf]
                                         : std::uint8_t{0xFF};
    }
    return address < rom_end_ ? rom_[address] : is_ram(address) ? ram_[address % kRamSize] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    address &= kAddress;
    if (is_pvi(address)) {
      pvi_.write(static_cast<std::uint8_t>(address & 0xFF), value);
    } else if (module_) {
      if (address >= kModuleHalf && address < 2 * kModuleHalf) {
        module_ram_[address - kModuleHalf] = value;
      }
    } else if (is_ram(address)) {
      ram_[address % kRamSize] = value;
    }
  }
  // 1800h, and 1000h too where no ROM is.
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    if (module_) {
      return address >= kModuleHalf && address < 2 * kModuleHalf;
    }
    constexpr std::uint16_t kRam = 0x1800;
    constexpr std::uint16_t kLowRam = 0x1000;
    return (address >= kRam && address < kRam + kRamSize) ||
           (rom_end_ <= kLowRam && address >= kLowRam && address < kLowRam + kRamSize);
  }
  [[nodiscard]] std::uint8_t keys_at(std::uint16_t address) const {
    const std::size_t column = address & 7u;
    const bool there = (address & 8) != 0 && column < kKeyColumns - 1;
    return static_cast<std::uint8_t>(kNoKeys | (there ? keys_.line(column) : 0u));
  }

  std::uint8_t read(std::uint16_t address) {
    bus_cycle();
    address &= kAddress;
    if (is_pvi(address)) {
      polled_ = polled_ || (address & 0xCE) == 0xCC;
      debug_.ram_access(address, false);
      return pvi_.read(static_cast<std::uint8_t>(address & 0xFF));
    }
    if (module_ && address == kTapeIn) {
      constexpr std::uint8_t kLow = 0x7F;
      return cassette_.ear() ? 0xFF : kLow;
    }
    polled_ = polled_ || is_board(address);
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    bus_cycle();
    address &= kAddress;
    if (is_board(address)) {
      effects_.write(value);
      pvi_.set_plain((value & Effects::kPlainColours) != 0);
      return;
    }
    if (is_pvi(address) || is_ram(address)) {
      debug_.ram_access(address, true);
    }
    if (module_ && address == kTapeOut) {
      cassette_.output((value & 0x80) != 0);
    }
    poke(address, value);
    if (module_ && instruction_ == kResetsStart && !program_.empty()) {
      put_start();
    }
  }

  void show_sticks() {
    for (std::size_t player = 0; player < kPlayers; ++player) {
      pvi_.set_pot(player, sticks_[player].value(flag_ ? 1 : 0));
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vc4000"}; }

  const bool stays_;
  MatrixKeyboard keys_;
  std::array<Stick, kPlayers> sticks_;
  Link link_;
  Cpu cpu_;
  S2636 pvi_;
  Effects effects_;
  SlotBay bay_;
  ImageSlot cartridge_slot_;
  Cassette cassette_;
  ImageSlot program_slot_;

  std::array<std::uint8_t, kLargestCartridge> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  bool module_ = false; // the Hobby Module is in the cartridge's place
  std::array<std::uint8_t, kModuleHalf> module_ram_{};
  std::vector<std::uint8_t> program_;
  std::uint16_t instruction_ = 0; // the address of the one that runs
  std::size_t rom_end_ = kPlainRom;
  std::vector<std::uint32_t> picture_;
  std::int32_t owed_ = 0; // dots that the CPU is ahead
  std::int32_t level_ = 0;
  int amplitude_ = 0;
  bool flag_ = false;

  S2650Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain pvi_domain_{"PVI", pvi_.registers()};
  ByteSpanDomain ram_domain_{"Cartridge RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain module_domain_{"Module RAM", std::span<std::uint8_t>(module_ram_)};
  ByteSpanDomain rom_domain_{"Cartridge", std::span<std::uint8_t>(rom_), false};
};

void Link::instruction_start(std::uint16_t address, bool interrupt) {
  machine_->instruction_ = address;
  machine_->debug_.instruction(address, interrupt);
}
std::uint8_t Link::fetch(std::uint16_t address) {
  machine_->bus_cycle();
  return machine_->peek(address);
}
std::uint8_t Link::read(std::uint16_t address) { return machine_->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
bool Link::sense() { return machine_->pvi_.vertical_reset(); }
void Link::flag_changed(bool level) {
  machine_->flag_ = level;
  machine_->show_sticks();
}
bool Link::interrupt_request() { return machine_->pvi_.interrupt(); }
std::uint8_t Link::interrupt_vector() { return machine_->pvi_.acknowledge(); }

struct Model {
  std::string_view value;
  std::string_view name;
};
constexpr std::array<Model, 5> kModels = {{{"vc4000", "Interton VC 4000"},
                                           {"apvs", "Radofin 1292 Advanced Programmable Video System"},
                                           {"mpu1000", "Acetronic MPU-1000"},
                                           {"database", "Voltmace Database"},
                                           {"rowtron", "Rowtron Television Computer System"}}};

class Vc4000Factory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vc4000",
                                "",
                                "Interton VC 4000",
                                "Interton VC 4000 and its relatives",
                                "Vitrine contributors",
                                "Europe's console of the late 1970s, sold in Germany by Interton and elsewhere under "
                                "some thirty other names, with keypads and two analogue sticks.",
                                "Interton",
                                1978};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Signetics 2650A, 0.89 MHz", "Signetics 2636 PVI",
                                             "2636's tone, noise and explosions", "37 bytes in the 2636",
                                             "cartridge; cassette with the Hobby Module"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({std::string(model.value), std::string(model.name)});
      }
      schema.add_enum("model", "Model",
                      "They are the same inside and play the same games, though the cartridges of one maker don't fit "
                      "the slot of another.",
                      "vc4000", models);
      schema.add_enum("sticks", "Sticks",
                      "Some makers' sticks spring back and others' stay where they are left. Games with bats, such as "
                      "Tennis or Bowling, are easier with those that stay.",
                      "centre", {{"centre", "Spring back"}, {"stay", "Stay"}});
      schema.add_bool("hobby", "Hobby Module",
                      "Radofin's module to write programs with, in the cartridge's place: a monitor, 2K of memory and "
                      "a cassette recorder. It needs its ROM.",
                      false);
      schema.for_models({"apvs"});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The console's.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kModuleRom,
         "Hobby Module's monitor",
         false,
         {{kModuleSha1, kModuleHalf, "HobbyModule.bin", KnownDump::Status::Ideal}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return all_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const auto model = std::ranges::find(kModels, params.sync_settings.get_string("model"), &Model::value);
    return std::make_unique<Vc4000>(params, std::string(model != kModels.end() ? model->name : kModels.front().name));
  }
};

} // namespace

const emu::CoreFactory& vc4000_factory() {
  static const Vc4000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
