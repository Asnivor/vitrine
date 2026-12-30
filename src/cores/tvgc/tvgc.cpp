// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Peter Trauner, Robbbert, Manfred Schneider (GPL-2.0-or-later)
// Derived from: MAME @ db241df3f0 src/mame/interton/vc4000.cpp (the keys' wiring, the program files)
// Modifications: Copyright (C) 2026 Vitrine contributors. Vitrine's own machine, with the extension board and tapes.

// The TV Games Computer that Elektor's readers could build from 1979: the parts of an Interton VC 4000 with a monitor
// program, memory, 28 keys and a cassette recorder. The extension board of 1981 has more memory and two sound
// generators.
//
//   0000h  the monitor, 2K
//   0800h  RAM, 2K, of which the monitor has the first C0h bytes; the extension's from 1000h to 1BFFh
//   19BFh  read: the tape, in bit 7; 1DBFh is the same
//   1D00h  the extension's two sound generators, sixteen registers each
//   1DFFh  written: the tape, by bit 7
//   1E88h  the keys, seven columns
//   1F00h  the PVI
//
// See docs/tvgc.md.

#include "cores/tvgc/tvgc.h"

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
#include "devices/sound/ay3891x/ay3891x.h"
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
using devices::Ay3891x;
using devices::S2636;
using vc4000::Effects;
using vc4000::kPlayers;
using vc4000::Stick;

// The PVI's clock, a dot; the CPU has a quarter of it, three clocks to a cycle, and the sound generators a half.
constexpr int kClockHz = 3'546'895;
constexpr int kDotsPerClock = 4;
constexpr int kDotsPerCycle = 3 * kDotsPerClock;
constexpr int kPsgHz = kClockHz / 2;

constexpr std::uint16_t kAddress = 0x1FFF;
constexpr std::uint16_t kRam = 0x0800;
constexpr std::uint16_t kUsersRam = 0x08C0;
constexpr std::uint16_t kBasicEnd = 0x1000;
constexpr std::uint16_t kExtendedEnd = 0x1C00;
constexpr std::uint16_t kPsgs = 0x1D00;
constexpr std::uint16_t kPvi = 0x1F00;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kProgramCounter = 0x08BE; // the monitor's: the high byte first
constexpr std::uint16_t kOnItsWay = 0x08BB;       // where the monitor goes last before a program

// The set shows 52 us of a line, and the PVI fills 51.9 of them. Two rows for each line.
constexpr int kVirtualWidth = 766;

// Black, blue, green, cyan, red, magenta, yellow and white.
constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000u, 0xFF1414E6u, 0xFF14C814u, 0xFF14DCDCu,
                                                   0xFFE61414u, 0xFFE614E6u, 0xFFE6DC14u, 0xFFEBEBEBu};

// ---- the keys ----
constexpr std::size_t kKeyColumns = 7; // from 1E88h up
constexpr int kStartColumn = 3;
constexpr std::uint8_t kNoKeys = 0x0F; // the lines that no key is on
constexpr const char* kResetKey = "Key Reset";

struct Cap {
  const char* control;
  const char* label;
  int column;
  int bit;
  const char* host;
  MatrixKey::Look look = MatrixKey::kPlain;
};

// As the book suggests. On a gamepad the first player's buttons are the left half's upper keys, the second's the
// right's.
std::vector<MatrixRow> key_rows() {
  constexpr auto kAccent = MatrixKey::kAccent;
  constexpr auto kModifier = MatrixKey::kModifier;
  static constexpr std::array<std::array<Cap, 7>, 4> kCaps = {{
      {{{"", "", -1, 0, ""},
        {"Key RCAS", "RCAS", 0, 7, "R, Pad1 X", kModifier},
        {"Key WCAS", "WCAS", 1, 7, "W, Pad1 A", kModifier},
        {"Key C", "C", 2, 7, "C, Pad1 B"},
        {"Key D", "D", 4, 7, "D, Pad2 X"},
        {"Key E", "E", 5, 7, "E, Pad2 A"},
        {"Key F", "F", 6, 7, "F, Pad2 B"}}},
      {{{"Key Start", "START", kStartColumn, 6, "Return, Pad1 Start, Pad2 Start", kAccent},
        {"Key BP", "BP 1/2", 0, 6, "T, Pad1 LB", kModifier},
        {"Key REG", "REG", 1, 6, "G, Pad1 Y", kModifier},
        {"Key 8", "8", 2, 6, "8, Keypad 8, Pad1 RB"},
        {"Key 9", "9", 4, 6, "9, Keypad 9, Pad2 LB"},
        {"Key A", "A", 5, 6, "A, Pad2 Y"},
        {"Key B", "B", 6, 6, "B, Pad2 RB"}}},
      {{{"", "", -1, 0, ""},
        {"Key PC", "PC", 0, 5, "P", kModifier},
        {"Key MEM", "MEM", 1, 5, "M", kModifier},
        {"Key 4", "4", 2, 5, "4, Keypad 4"},
        {"Key 5", "5", 4, 5, "5, Keypad 5"},
        {"Key 6", "6", 5, 5, "6, Keypad 6"},
        {"Key 7", "7", 6, 5, "7, Keypad 7"}}},
      {{{kResetKey, "RESET", -1, 0, "Backspace", kAccent},
        {"Key Minus", "-", 0, 4, "-, Keypad -", kModifier},
        {"Key Plus", "+", 1, 4, "=, Keypad +, Pad1 Back", kModifier},
        {"Key 0", "0", 2, 4, "0, Keypad 0"},
        {"Key 1", "1", 4, 4, "1, Keypad 1"},
        {"Key 2", "2", 5, 4, "2, Keypad 2"},
        {"Key 3", "3", 6, 4, "3, Keypad 3"}}},
  }};
  std::vector<MatrixRow> rows;
  for (const auto& caps : kCaps) {
    MatrixRow row;
    for (const Cap& cap : caps) {
      MatrixKey key;
      key.control = cap.control;
      key.label = cap.label;
      key.line = cap.column;
      key.bit = cap.bit;
      key.host = cap.host;
      key.look = cap.look;
      row.keys.push_back(key);
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

// ---- programs ----
using vc4000::Program;

// A .tvc, or a .pgm: all of the memory from 0 up, of which the first byte is a 0 and the next two say where it starts.
Program read_program(std::span<const std::uint8_t> image) {
  if (const auto program = vc4000::read_tvc(image)) {
    if (program->address >= kRam && program->address + program->bytes.size() <= kAddress + 1u) {
      return *program;
    }
  } else if (image.size() > kUsersRam && image.size() <= kAddress + 1u && image[0] == 0) {
    return {kUsersRam, static_cast<std::uint16_t>(image[1] << 8 | image[2]), image.subspan(kUsersRam)};
  }
  throw std::runtime_error("This isn't a program for the TV Games Computer (.tvc, or .pgm of its memory).");
}

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The TV Games Computer's tapes are WAV or CSW recordings.");
}

class Tvgc;

struct Link {
  Tvgc* machine_;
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

class Tvgc final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::S2650<Link>;
  friend Link;

public:
  explicit Tvgc(const CoreCreateParams& params)
      : MachineBase("Elektor TV Games Computer", kClockHz, S2636::kFrameClocks),
        stays_(params.sync_settings.get_string("sticks") == "stay"),
        extended_(params.sync_settings.get_string("model") == "extended"),
        effects_fitted_(params.sync_settings.get_bool("effects")), ram_end_(extended_ ? kExtendedEnd : kBasicEnd),
        keys_(controller_, key_rows()), reset_key_(keys_.key_index(kResetKey)),
        sticks_{Stick(controller_, "P1"), Stick(controller_, "P2")}, link_{this}, cpu_(link_),
        cassette_({}, read_cassette, clock_, kClockHz),
        program_slot_(
            {"program", "Program (straight into memory)", {"tvc", "pgm"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_program(image)); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              if (!image.empty() && !restored) {
                put_program(read_program(image));
              }
            }),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_).first(static_cast<std::size_t>(ram_end_ - kRam))) {
    const auto rom = params.firmware ? params.firmware("tvgc.monitor") : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error("The TV Games Computer needs its monitor (tvgc.monitor): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
    picture_.assign(static_cast<std::size_t>(S2636::kWidth) * S2636::kHeight, kColours[0]);
    for (Ay3891x& psg : psgs_) {
      psg.set_variant(Ay3891x::Variant::AY_3_8910);
      psg.init_variable(kPsgHz, kClockHz);
      psg.set_pan(Ay3891x::Pan::Mono);
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(pvi_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    cassette_.sample(input);
    for (Stick& stick : sticks_) {
      stick.sample(input, stays_);
    }
    show_sticks();
    const bool pressed = keys_.pressed(reset_key_);
    if (pressed && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = pressed;
    const bool stopped = reset_held_ || reset_key_held_;
    while (frame_cycle_ < frame_cycles_) {
      const int clocks = stopped ? 1 : cpu_.step();
      owed_ += clocks * kDotsPerClock;
      run_dots(std::max(owed_, 0));
    }
    const auto dots = pvi_.picture();
    std::ranges::transform(dots, picture_.begin(), [](std::uint8_t colour) { return kColours[colour & 7u]; });
    if (extended_) {
      for (Ay3891x& psg : psgs_) {
        psg.end_frame(synth_, frame_cycles_);
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), S2636::kWidth, S2636::kHeight, S2636::kWidth, kVirtualWidth, 2 * S2636::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 9'000;
    const int volume = static_cast<int>(settings.get_int("volume"));
    amplitude_ = volume * kLoudest / 100;
    for (Ay3891x& psg : psgs_) {
      psg.set_volume(volume);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    cassette_.sync_state(archive);
    program_slot_.sync_state(archive);
    archive.section("tvgc", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("owed", owed_);
      archive.sync("level", level_);
      archive.sync("flag", flag_);
      archive.sync("reset_key_held", reset_key_held_);
      archive.sync("pvi_waits", pvi_waits_);
      archive.sync_array("start", std::span(start_));
      archive.sync("start_waits", start_waits_);
      archive.sync_array("pvi_part", std::span(pvi_part_));
      archive.sync("mixer", mixer_);
      archive.sync("pvi_volume", pvi_volume_);
      archive.sync_array("picture", std::span(picture_));
      for (std::size_t player = 0; player < kPlayers; ++player) {
        sticks_[player].sync_state(archive, "stick" + std::to_string(player));
      }
      cpu_.sync_state(archive);
      pvi_.sync_state(archive, "pvi");
    });
    effects_.sync_state(archive);
    archive.section("effects_board", 1, [&] { archive.sync("used", effects_used_); });
    for (std::size_t psg = 0; psg < psgs_.size(); ++psg) {
      archive.section("psg" + std::to_string(psg), 1, [&] { psgs_[psg].sync_state(archive); });
    }
  }

private:
  // ---- programs ----
  // Some are long enough to go on into the PVI, for its spare bytes and the grid. The monitor would wipe those when it
  // starts, so they go in when it lets the program go.
  void put_program(const Program& program) {
    for (std::size_t index = 0; index < program.bytes.size(); ++index) {
      const std::size_t address = program.address + index;
      if (address < ram_end_ && address >= kUsersRam) {
        ram_[address - kRam] = program.bytes[index];
      }
    }
    start_ = {static_cast<std::uint8_t>(program.start >> 8), static_cast<std::uint8_t>(program.start & 0xFF)};
    start_waits_ = true;
    std::ranges::copy(start_, ram_.begin() + (kProgramCounter - kRam));
    // from the fourth object's spare bytes to the end of the grid; what comes after is the chip's settings
    constexpr std::size_t kFirst = 0x50;
    pvi_part_.fill(0);
    pvi_waits_ = program.address + program.bytes.size() > kPvi + kFirst;
    for (std::size_t offset = kFirst; pvi_waits_ && offset < pvi_part_.size(); ++offset) {
      const std::size_t index = kPvi + offset - program.address;
      pvi_part_[offset] = index < program.bytes.size() ? program.bytes[index] : std::uint8_t{0};
    }
  }
  // The START key wipes the program counter, after which a tape would be read, and does so again while it is held. A
  // program that is there already keeps its own through these wipes until it runs.
  [[nodiscard]] std::uint8_t kept_start(std::uint16_t address) {
    if (!is_program_counter(address)) {
      return 0;
    }
    return start_waits_ ? start_[address - kProgramCounter] : std::uint8_t{0};
  }
  [[nodiscard]] static bool is_program_counter(std::uint16_t address) {
    return address == kProgramCounter || address == kProgramCounter + 1;
  }
  void let_program_go() {
    start_waits_ = false;
    if (pvi_waits_) {
      put_pvi_part();
    }
  }
  void put_pvi_part() {
    constexpr std::size_t kFirst = 0x50;
    for (std::size_t offset = kFirst; offset < pvi_part_.size(); ++offset) {
      pvi_.write(static_cast<std::uint8_t>(offset), pvi_part_[offset]);
    }
    pvi_waits_ = false;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    pvi_.reset();
    cpu_.power_on();
    owed_ = 0;
    pvi_waits_ = false;
    start_waits_ = false;
    reset_psgs();
  }
  void reset_line() override {
    cpu_.reset();
    reset_psgs();
  }
  void reset_psgs() {
    for (Ay3891x& psg : psgs_) {
      psg.update(synth_, static_cast<int>(sound_time()));
      psg.reset();
    }
    mixer_ = 0;
    pvi_volume_ = 0;
    effects_.reset();
    effects_used_ = false;
  }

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
  // The first generator's port A sets how loud the PVI is, in sixteen steps, once it is an output.
  void put_sound() {
    constexpr int kSteps = 15;
    constexpr std::uint8_t kPortAOut = 0x40;
    const int steps = (mixer_ & kPortAOut) != 0 ? pvi_volume_ & kSteps : kSteps;
    int part = pvi_.sound() ? Effects::kPart : 0;
    if (effects_used_) {
      part = effects_.line(pvi_.sound(), pvi_.sound_off());
    }
    const int level = part * amplitude_ / Effects::kPart * steps / kSteps;
    if (level != level_) {
      synth_.add_delta(sound_time(), level - level_, level - level_);
      level_ = level;
    }
  }
  void bus_cycle() { run_dots(kDotsPerCycle); }

  // ---- the bus ----
  // The first board leaves lines out, so that much comes again; the extension's decoder is exact where it has RAM.
  [[nodiscard]] bool is_pvi(std::uint16_t address) const {
    return address >= kPvi || (!extended_ && (address & 0x1700) == 0x1700);
  }
  [[nodiscard]] bool is_keys(std::uint16_t address) const {
    return (address & 0x1F80) == 0x1E80 || (!extended_ && (address & 0x1780) == 0x1680);
  }
  [[nodiscard]] bool is_tape(std::uint16_t address) const {
    constexpr std::uint16_t kInputs = 0x199C;
    return extended_ ? (address & 0x1FDC) == kInputs || (address & 0x1EC0) == 0x1C80 : (address & 0x1B80) == 0x1980;
  }
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    return address >= kRam && address < ram_end_ && !is_tape(address);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    address &= kAddress;
    if (address < kRomSize) {
      return rom_[address];
    }
    if (is_ram(address)) {
      return ram_[address - kRam];
    }
    if (is_pvi(address)) {
      return pvi_.peek(static_cast<std::uint8_t>(address & 0xFF));
    }
    if (is_keys(address)) {
      const std::size_t column = address & 7u;
      const bool there = (address & 8) != 0 && column < kKeyColumns;
      return static_cast<std::uint8_t>(kNoKeys | (there ? keys_.line(column) : 0u));
    }
    return 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    address &= kAddress;
    if (is_ram(address)) {
      ram_[address - kRam] = value;
    } else if (is_pvi(address)) {
      pvi_.write(static_cast<std::uint8_t>(address & 0xFF), value);
    }
  }

  std::uint8_t read(std::uint16_t address) {
    constexpr std::uint8_t kNoTape = 0x7F;
    bus_cycle();
    address &= kAddress;
    if (is_ram(address)) {
      debug_.ram_access(address, false);
    } else if (is_pvi(address)) {
      polled_ = polled_ || (address & 0xCE) == 0xCC;
      debug_.ram_access(address, false);
      return pvi_.read(static_cast<std::uint8_t>(address & 0xFF));
    } else if (is_keys(address)) {
      polled_ = true;
    } else if (is_tape(address) && (address & 0x23) == 0x23) {
      return cassette_.ear() ? 0xFF : kNoTape;
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    bus_cycle();
    address &= kAddress;
    if (is_ram(address) || is_pvi(address)) {
      debug_.ram_access(address, true);
      // another address, from the keys or a tape, takes the place of the program's
      start_waits_ = start_waits_ && (value == 0 || !is_program_counter(address));
      poke(address, value == 0 ? kept_start(address) : value);
    } else if (extended_ && (address & 0x1FE0) == kPsgs) {
      write_psg((address & 0x10) != 0 ? 1 : 0, address & 0x0F, value);
    } else if (extended_ ? (address & 0x1EC0) == 0x1CC0 : (address & 0x1B80) == 0x1980) {
      cassette_.output((value & 0x80) != 0);
    } else if (effects_fitted_ && is_keys(address)) {
      // The monitor clears the register, and the earliest programs know nothing of it: they are to be heard as well.
      effects_.write(value);
      effects_used_ = effects_used_ || value != 0;
    }
  }
  void write_psg(std::size_t which, int reg, std::uint8_t value) {
    constexpr int kMixer = 7;
    constexpr int kPortA = 14;
    Ay3891x& psg = psgs_[which];
    psg.update(synth_, static_cast<int>(sound_time()));
    psg.select_register(reg);
    psg.write(value);
    if (which == 0 && reg == kMixer) {
      mixer_ = value;
    } else if (which == 0 && reg == kPortA) {
      pvi_volume_ = value;
    }
  }

  void show_sticks() {
    for (std::size_t player = 0; player < kPlayers; ++player) {
      pvi_.set_pot(player, sticks_[player].value(flag_ ? 1 : 0));
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tvgc"}; }

  const bool stays_;
  const bool extended_;
  const bool effects_fitted_;
  const std::uint16_t ram_end_;
  MatrixKeyboard keys_;
  const std::size_t reset_key_;
  std::array<Stick, kPlayers> sticks_;
  Link link_;
  Cpu cpu_;
  S2636 pvi_;
  std::array<Ay3891x, 2> psgs_;
  SlotBay bay_;
  Cassette cassette_;
  ImageSlot program_slot_;

  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kExtendedEnd - kRam> ram_{};
  std::array<std::uint8_t, 0xB0> pvi_part_{};
  std::vector<std::uint32_t> picture_;
  std::int32_t owed_ = 0; // dots that the CPU is ahead
  std::int32_t level_ = 0;
  int amplitude_ = 0;
  Effects effects_;
  bool effects_used_ = false; // by a program, since the reset
  std::uint8_t mixer_ = 0;    // the first generator's registers 7 and 14
  std::uint8_t pvi_volume_ = 0;
  bool flag_ = false;
  bool reset_key_held_ = false;
  bool pvi_waits_ = false;
  std::array<std::uint8_t, 2> start_{}; // the program's address, high byte first, which waits for PC and +
  bool start_waits_ = false;

  S2650Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain pvi_domain_{"PVI", pvi_.registers()};
  ByteSpanDomain rom_domain_{"Monitor", std::span<std::uint8_t>(rom_), false};
};

void Link::instruction_start(std::uint16_t address, bool interrupt) {
  if (address == kOnItsWay) {
    machine_->let_program_go();
  }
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

class TvgcFactory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tvgc",
                                "",
                                "Elektor TV Games Computer",
                                "Elektor TV Games Computer",
                                "Vitrine contributors",
                                "The console that Elektor's readers soldered themselves, on which they could write "
                                "games of their own and keep them on tape.",
                                "Elektor",
                                1979};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Signetics 2650A, 0.89 MHz", "Signetics 2636 PVI",
                                             "2636's tone, noise, explosions, two AY-3-8910", "5 KB", "cassette"},
                                            {"basic", "", "", "2636's tone, noise, explosions", "2 KB", ""}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The extension board of 1981 has 3K more memory and two sound generators. Programs for the first "
                      "board run on both.",
                      "extended",
                      {{"extended", "TV Games Computer with the extension board"}, {"basic", "TV Games Computer"}});
      schema.add_enum("sticks", "Sticks",
                      "Builders took what sticks they found: some spring back and others stay where they are left.",
                      "centre", {{"centre", "Spring back"}, {"stay", "Stay"}});
      schema.add_bool(
          "effects", "Noise and explosions",
          "The small sound board of the VC 4000, which Elektor's later programs use for shots and explosions. "
          "Without it there is only the tone.",
          true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The computer's.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"tvgc.monitor",
         "TV Games Computer monitor",
         true,
         {{"6823b5a22582344016415f2a37f9f3a2dc75d2a7", kRomSize, "Elektor TV Games Computer"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(key_rows());
    bindings.merge(vc4000::stick_bindings());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Tvgc>(params); }
};

} // namespace

const CoreFactory& tvgc_factory() {
  static const TvgcFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
