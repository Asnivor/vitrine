// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/trainer/instruct.cpp (BSD-3-Clause, Robbbert), for the ports, the keys' wiring and the
// program files
// Modifications: written anew as a machine of Vitrine's, with the last address register, single steps and breakpoints
// as the monitor's listing uses them, and the port's selector

// The Signetics Instructor 50 (1978), which taught the 2650: a console with eight digits, two keypads, and eight
// switches and lights that are the user's port.
//
//   0000-0FFE  RAM, of which the console has 512 bytes; 0FFF can be the user's port
//   1780-17FF  the RAM of the 2656; the monitor has its variables from 17C0
//   1800-1FFF  the monitor, USE, in the 2656's ROM
//   2000-7FFF  for memory on the S-100 connector
//
//   extended ports  07 the user's; F8 the tape (bit 3 its level, bit 4 its output on, bit 7 its input to SENSE);
//                   F9 the segments; FA the digits, which are the keys' columns too; FB single step;
//                   FC and FD the last address register; FE the keys' rows
//
// The board brings the CPU into the monitor by itself: when MON is pressed, after a WRTC, which is what a breakpoint
// is, and after one instruction once the monitor has written to FB. The address that would have come next is kept in
// the last address register.
//
// See docs/instructor50.md.

#include "cores/boards/instructor50.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/s2650_debug.h"
#include "devices/cpu/s2650/s2650.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using boards::BoardMachine;
using boards::BoardPanel;
using boards::Colour;
using boards::Drawing;

constexpr int kClockHz = 3'579'545 / 4;
constexpr int kFrameCycles = kClockHz / 60;

constexpr std::uint16_t kAddress = 0x7FFF;
constexpr std::uint16_t kPortInMemory = 0x0FFF;
constexpr std::uint16_t kMonitorRam = 0x1780;
constexpr std::uint16_t kRom = 0x1800;
constexpr std::uint16_t kRomEnd = 0x2000;
constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kProgramCounter = 0x17E8; // the monitor's: the high byte first
constexpr int kBranchClocks = 9;                  // the branch that the board puts on the bus

constexpr std::size_t kDigits = 8;
constexpr std::size_t kSwitches = 8;
constexpr std::size_t kFlagLamp = 8; // after the port's eight
constexpr std::size_t kRunLamp = 9;
constexpr std::size_t kLamps = 10;

// Port F8's bits.
constexpr std::uint8_t kTapeLevel = 0x08;
constexpr std::uint8_t kTapeOutput = 0x10;
constexpr std::uint8_t kTapeInput = 0x80;

// ---- the keys ----

MatrixKey key(const char* control, const char* label, int digit, int row, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.line = digit;
  made.bit = row;
  made.host = host;
  made.look = look;
  return made;
}

std::vector<MatrixRow> function_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key SENS", "SENS", -1, 0, "U", kAccent), key("Key WCAS", "WCAS", 4, 0, "W", kModifier),
        key("Key BKPT", "BKPT", 5, 0, "K", kModifier)},
       0.0f},
      {{key("Key INT", "INT", -1, 0, "I", kAccent), key("Key RCAS", "RCAS", 4, 1, "L", kModifier),
        key("Key REG", "REG", 5, 1, "R", kModifier)},
       0.0f},
      {{key("Key MON", "MON", -1, 0, "Insert", kAccent), key("Key STEP", "STEP", 4, 2, "S", kModifier),
        key("Key MEM", "MEM", 5, 2, "M", kModifier)},
       0.0f},
      {{key("Key RST", "RST", -1, 0, "Backspace", kAccent), key("Key RUN", "RUN", 4, 3, "G", kModifier),
        key("Key ENT/NXT", "ENT/NXT", 5, 3, "Return, Keypad Enter", kModifier)},
       0.0f},
  };
}

std::vector<MatrixRow> digit_rows() {
  return {
      {{key("Key C", "C", 0, 3, "C"), key("Key D", "D", 1, 3, "D"), key("Key E", "E", 2, 3, "E"),
        key("Key F", "F", 3, 3, "F")},
       0.0f},
      {{key("Key 8", "8", 0, 2, "8, Keypad 8"), key("Key 9", "9", 1, 2, "9, Keypad 9"), key("Key A", "A", 2, 2, "A"),
        key("Key B", "B", 3, 2, "B")},
       0.0f},
      {{key("Key 4", "4", 0, 1, "4, Keypad 4"), key("Key 5", "5", 1, 1, "5, Keypad 5"),
        key("Key 6", "6", 2, 1, "6, Keypad 6"), key("Key 7", "7", 3, 1, "7, Keypad 7")},
       0.0f},
      {{key("Key 0", "0", 0, 0, "0, Keypad 0"), key("Key 1", "1", 1, 0, "1, Keypad 1"),
        key("Key 2", "2", 2, 0, "2, Keypad 2"), key("Key 3", "3", 3, 0, "3, Keypad 3")},
       0.0f},
  };
}

// The port's switches, bit 7 at the left, and the one that says where an interrupt goes.
constexpr std::array<const char*, kSwitches> kSwitchControls{"Switch 0", "Switch 1", "Switch 2", "Switch 3",
                                                             "Switch 4", "Switch 5", "Switch 6", "Switch 7"};
constexpr const char* kIndirectControl = "Switch INDIRECT";

std::vector<MatrixRow> keyboard_rows() {
  MatrixRow switches;
  for (std::size_t bit = kSwitches; bit-- > 0;) {
    switches.keys.push_back(key(kSwitchControls[bit], kSwitchControls[bit] + 7, -1, 0, ""));
  }
  switches.keys.push_back(key(kIndirectControl, "INDIR", -1, 0, "", MatrixKey::kModifier));

  std::vector<MatrixRow> rows{switches};
  const auto functions = function_rows();
  const auto digits = digit_rows();
  for (std::size_t row = 0; row < functions.size(); ++row) {
    MatrixRow both = functions[row];
    both.keys.insert(both.keys.end(), digits[row].keys.begin(), digits[row].keys.end());
    rows.push_back(both);
  }
  return rows;
}

// ---- the console ----

constexpr int kPictureWidth = 1120;
constexpr int kPictureHeight = 760;
constexpr Colour kCase{222, 220, 210};
constexpr Colour kFront{30, 52, 104};
constexpr Colour kPrint{236, 238, 240};

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.shaded_box(8, 8, kPictureWidth - 16, kPictureHeight - 16, 26, {236, 234, 226}, {196, 194, 184});
  board.box(40, 40, kPictureWidth - 80, kPictureHeight - 80, 10, kFront);
  board.text("signetics", {180, 74}, 28, kPrint);
  board.text("INSTRUCTOR 50", {900, 74}, 26, kPrint);

  board.box(170, 110, 780, 126, 6, {8, 8, 10});
  board.shaded_box(178, 118, 764, 110, 4, {58, 10, 12}, {30, 5, 7});
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {232 + static_cast<double>(digit) * 94, 173};
    shape.height = 76;
    panel.add_digit(shape);
  }

  // the user's port: lights over switches, bit 7 at the left
  constexpr double kPitch = 84;
  constexpr double kFirst = 100;
  const auto column = [](std::size_t bit) { return kFirst + static_cast<double>(kSwitches - 1 - bit) * kPitch; };
  board.text("INPUT/OUTPUT PORT", {kFirst + 3.5 * kPitch, 262}, 13, kPrint);
  for (std::size_t bit = 0; bit < kSwitches; ++bit) {
    panel.add_lamp({{column(bit), 288}, 9, {255, 44, 30}});
    board.text(kSwitchControls[bit] + 7, {column(bit), 312}, 14, kPrint);
    BoardPanel::Key slide;
    slide.control = kSwitchControls[bit];
    slide.x = column(bit) - 30;
    slide.y = 326;
    slide.width = 60;
    slide.height = 28;
    slide.kind = BoardPanel::Key::Kind::Slide;
    panel.add_key(slide);
  }
  board.text("0      1", {kFirst + 3.5 * kPitch, 372}, 11, kPrint);
  panel.add_lamp({{816, 288}, 9, {255, 44, 30}});
  board.text("FLAG", {816, 312}, 14, kPrint);
  panel.add_lamp({{886, 288}, 9, {90, 255, 80}});
  board.text("RUN", {886, 312}, 14, kPrint);
  BoardPanel::Key indirect;
  indirect.control = kIndirectControl;
  indirect.x = 960;
  indirect.y = 326;
  indirect.width = 66;
  indirect.height = 28;
  indirect.kind = BoardPanel::Key::Kind::Slide;
  panel.add_key(indirect);
  board.text("INTERRUPT", {993, 288}, 13, kPrint);
  board.text("DIR   INDIR", {993, 312}, 12, kPrint);

  boards::PadLook look;
  look.left = 74;
  look.top = 400;
  look.pitch_x = 128;
  look.pitch_y = 76;
  look.width = 112;
  look.height = 60;
  look.modifier = {{206, 210, 214}, {24, 28, 40}};
  look.accent = {{226, 112, 40}, {28, 20, 14}};
  add_pad(panel, function_rows(), look);
  look.left = 520;
  look.plain = {{244, 244, 240}, {24, 26, 34}};
  look.pitch_x = 134;
  look.width = 116;
  add_pad(panel, digit_rows(), look);
}

// ---- the machine ----

// Which addresses the user's port answers at: one of three, by a selector on the console.
enum class PortAt { Extended, NonExtended, Memory };
PortAt port_of(const SettingsValues& settings) {
  const std::string port = settings.get_string("port");
  return port == "memory" ? PortAt::Memory : port == "data" ? PortAt::NonExtended : PortAt::Extended;
}

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Instructor 50's tapes are WAV or CSW recordings.");
}

class Instructor50;

struct Link {
  Instructor50* machine_;
  void instruction_start(std::uint16_t address, bool interrupt);
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  std::uint8_t read_control() { return 0xFF; }
  void write_control(std::uint8_t value);
  std::uint8_t read_data();
  void write_data(std::uint8_t value);
  bool sense();
  void flag_changed(bool level);
  bool interrupt_request();
  std::uint8_t interrupt_vector();
};

class Instructor50 final : public BoardMachine {
  using Cpu = devices::S2650<Link>;
  friend Link;

public:
  explicit Instructor50(const CoreCreateParams& params)
      : BoardMachine({"Instructor 50", "instructor50", kClockHz, kFrameCycles, kDigits, static_cast<int>(kDigits) + 1,
                      kPictureWidth, kPictureHeight, kCase},
                     keyboard_rows(), {"pgm", "hex", "txt", "bin"}, read_program),
        port_at_(port_of(params.sync_settings)),
        mains_interrupts_(params.sync_settings.get_string("interrupt") == "mains"),
        ram_end_(params.sync_settings.get_string("ram") == "512" ? 0x0200 : 0x1000),
        expansion_(params.sync_settings.get_string("ram") == "28672"), link_{this}, cpu_(link_),
        cassette_({}, read_cassette, clock_, kClockHz),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(memory_).first(ram_end_)), sense_key_(keyboard_.key_index("Key SENS")),
        interrupt_key_(keyboard_.key_index("Key INT")), monitor_key_(keyboard_.key_index("Key MON")),
        reset_key_(keyboard_.key_index("Key RST")), indirect_key_(keyboard_.key_index(kIndirectControl)) {
    for (std::size_t bit = 0; bit < kSwitches; ++bit) {
      switch_keys_[bit] = keyboard_.key_index(kSwitchControls[bit]);
    }
    const auto rom = params.firmware ? params.firmware("instructor50.use") : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error("The Instructor 50 needs its monitor (instructor50.use): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), memory_.begin() + kRom);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(monitor_ram_domain_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    cassette_.sample(input);
    sample_keys();
    const bool stopped = reset_key_held_ || reset_held_;
    while (frame_cycle_ < kFrameCycles) {
      if (stopped) {
        advance_clock(kFrameCycles - frame_cycle_);
        break;
      }
      if (into_monitor_) {
        enter_monitor();
      }
      const bool users = cpu_.PC < kMonitorRam || cpu_.PC >= kRomEnd;
      const int clocks = cpu_.step();
      if (users && single_step_) {
        single_step_ = false;
        into_monitor_ = true;
      }
      if (!cpu_.Halted) {
        running_clocks_ += clocks;
      }
      advance_clock(clocks);
    }
    if (mains_interrupts_ && !stopped) { // the first comes a cycle of the mains after the reset
      interrupt_ = true;
    }
    return finish_frame(flags);
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("instructor50", 1, [&] {
      archive.sync_array("ram", std::span(memory_).first(ram_end_));
      archive.sync_array("monitor_ram", std::span(memory_).subspan(kMonitorRam, kRom - kMonitorRam));
      if (expansion_) {
        archive.sync_array("expansion", std::span(memory_).subspan(kRomEnd));
      }
      cpu_.sync_state(archive);
      cassette_.sync_state(archive);
      for (boards::Toggle& toggle : switches_) {
        toggle.sync_state(archive, "switch");
      }
      indirect_.sync_state(archive, "indirect");
      archive.sync("user_port", user_port_);
      archive.sync("tape_port", tape_port_);
      archive.sync("segments", segments_);
      archive.sync("digit", digit_);
      archive.sync("last_address", last_address_);
      archive.sync("flag", flag_);
      archive.sync("single_step", single_step_);
      archive.sync("into_monitor", into_monitor_);
      archive.sync("interrupt", interrupt_);
      archive.sync("interrupt_key_held", interrupt_key_held_);
      archive.sync("monitor_key_held", monitor_key_held_);
      archive.sync("reset_key_held", reset_key_held_);
    });
    show_switches();
  }

private:
  // ---- programs ----
  // A .pgm is memory from 0 up, its first byte C5 where the RST key's branch belongs, and the branch's address. What it
  // has at 1780 is for the 2656's RAM, and from 2000 for the expansion's.
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    constexpr std::uint8_t kSignature = 0xC5;
    constexpr std::size_t kShortest = 0x100;
    if (image.size() < kShortest || image[0] != kSignature || image.size() > kAddress + 1u) {
      return program_or_bytes(image, 0);
    }
    const std::size_t start = image[1] * 256u + image[2];
    if (start >= image.size()) {
      throw std::runtime_error("This program starts after its own end.");
    }
    Program program;
    program.start = static_cast<std::uint16_t>(start);
    const auto take = [&](std::size_t from, std::size_t end) {
      if (from < image.size()) {
        const auto part = image.subspan(from, std::min(end, image.size()) - from);
        program.blocks.push_back({static_cast<std::uint16_t>(from), {part.begin(), part.end()}});
      }
    };
    constexpr std::size_t kUsersPartEnd = 0x17C0;
    take(0, kPortInMemory);
    take(kMonitorRam, kUsersPartEnd);
    take(kRomEnd, kAddress + 1u);
    constexpr std::uint8_t kBranchAlways = 0x1F;
    program.blocks.front().data[0] = kBranchAlways;
    return program;
  }

  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    poke(kProgramCounter, static_cast<std::uint8_t>(start >> 8));
    poke(kProgramCounter + 1, static_cast<std::uint8_t>(start & 0xFF));
  }

  // ---- power, reset and the ways into the monitor ----
  void power_on() override {
    std::fill(memory_.begin(), memory_.begin() + ram_end_, std::uint8_t{0});
    std::fill(memory_.begin() + kMonitorRam, memory_.begin() + kRom, std::uint8_t{0});
    if (expansion_) {
      std::fill(memory_.begin() + kRomEnd, memory_.end(), std::uint8_t{0});
    }
    cpu_.power_on();
    restart_board();
    reset_line();
    into_monitor_ = true;
  }
  void reset_line() override {
    cpu_.reset();
    user_port_ = 0;
    tape_port_ = 0;
    segments_ = 0;
    digit_ = 0;
    single_step_ = false;
    into_monitor_ = false;
    interrupt_ = false;
    update_display();
  }
  void enter_monitor() {
    into_monitor_ = false;
    single_step_ = false;
    last_address_ = cpu_.PC;
    cpu_.PC = kRom;
    cpu_.Halted = false;
    advance_clock(kBranchClocks);
  }

  // ---- the keys and switches outside the matrix ----
  void sample_keys() {
    bool moved = indirect_.sample(keyboard_.pressed(indirect_key_));
    for (std::size_t bit = 0; bit < kSwitches; ++bit) {
      moved = switches_[bit].sample(keyboard_.pressed(switch_keys_[bit])) || moved;
    }
    if (moved) {
      show_switches();
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    const bool monitor = keyboard_.pressed(monitor_key_);
    if (monitor && !monitor_key_held_) {
      into_monitor_ = true;
    }
    monitor_key_held_ = monitor;
    // The key, or the 60 Hz of the mains, once a frame.
    const bool interrupt = keyboard_.pressed(interrupt_key_);
    if (interrupt && !interrupt_key_held_) {
      interrupt_ = true;
    }
    interrupt_key_held_ = interrupt;
  }
  void show_switches() {
    for (std::size_t bit = 0; bit < kSwitches; ++bit) {
      set_switch(kSwitchControls[bit], switches_[bit].on());
    }
    set_switch(kIndirectControl, indirect_.on());
  }

  FrameResult finish_frame(RunFlags flags) {
    constexpr std::uint8_t kLit = 255;
    std::array<std::uint8_t, kLamps> lamps{};
    for (std::size_t bit = 0; bit < kSwitches; ++bit) {
      lamps[bit] = ((user_port_ >> bit) & 1) != 0 ? kLit : std::uint8_t{0};
    }
    lamps[kFlagLamp] = flag_ ? kLit : std::uint8_t{0};
    lamps[kRunLamp] = running_clocks_ > 0 ? kLit : std::uint8_t{0};
    running_clocks_ = 0;
    return end_board_frame(flags, lamps);
  }

  // ---- memory ----
  [[nodiscard]] bool in_ram(std::uint16_t address) const {
    return address < ram_end_ || (address >= kMonitorRam && address < kRom) || (expansion_ && address >= kRomEnd);
  }
  [[nodiscard]] bool is_port(std::uint16_t address) const {
    return address == kPortInMemory && port_at_ == PortAt::Memory;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t full) const {
    const std::uint16_t address = full & kAddress;
    if (is_port(address)) {
      return switches();
    }
    const bool rom = address >= kRom && address < kRomEnd;
    return rom || in_ram(address) ? memory_[address] : 0xFF;
  }
  void poke(std::uint16_t full, std::uint8_t value) {
    const std::uint16_t address = full & kAddress;
    if (in_ram(address)) {
      memory_[address] = value;
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_port(address & kAddress)) {
      user_port_ = value;
    } else {
      poke(address, value);
    }
  }

  // ---- the ports ----
  [[nodiscard]] std::uint8_t switches() const {
    std::uint8_t value = 0;
    for (std::size_t bit = 0; bit < kSwitches; ++bit) {
      value |= static_cast<std::uint8_t>(switches_[bit].on() ? 1u << bit : 0u);
    }
    return value;
  }
  std::uint8_t read_port(int port) {
    switch (port) {
    case 0x07:
      polled_ = true;
      return port_at_ == PortAt::Extended ? switches() : 0xFF;
    case 0xFC:
      return static_cast<std::uint8_t>(last_address_ & 0xFF);
    case 0xFD:
      return static_cast<std::uint8_t>((last_address_ >> 8) & 0x7F);
    case 0xFE:
      return read_keys();
    default:
      return 0xFF;
    }
  }
  void write_port(int port, std::uint8_t value) {
    debug_.port_write(static_cast<std::uint32_t>(port), value);
    switch (port) {
    case 0x07:
      if (port_at_ == PortAt::Extended) {
        user_port_ = value;
      }
      break;
    case 0xF8:
      tape_port_ = value;
      cassette_.output((value & kTapeOutput) != 0 && (value & kTapeLevel) != 0);
      break;
    case 0xF9:
      segments_ = value;
      update_display();
      break;
    case 0xFA:
      digit_ = value;
      update_display();
      break;
    case 0xFB:
      single_step_ = true;
      break;
    default:
      break;
    }
  }
  std::uint8_t read_data() {
    polled_ = true;
    return port_at_ == PortAt::NonExtended ? switches() : 0xFF;
  }
  void write_data(std::uint8_t value) {
    if (port_at_ == PortAt::NonExtended) {
      user_port_ = value;
    }
  }
  // A WRTC in the user's program is a breakpoint.
  void write_control() {
    if (cpu_.PC < kMonitorRam || cpu_.PC >= kRomEnd) {
      into_monitor_ = true;
    }
  }

  std::uint8_t read_keys() {
    constexpr std::size_t kKeyColumns = 6;
    polled_ = true;
    unsigned rows = 0;
    for (std::size_t column = 0; column < kKeyColumns; ++column) {
      if (((digit_ >> column) & 1) != 0) {
        rows |= keyboard_.line(column);
      }
    }
    return static_cast<std::uint8_t>(~rows & 0x0F);
  }
  void update_display() { digits_.show(clock_, digit_, segments_); }
  bool sense() {
    if ((tape_port_ & kTapeInput) != 0) {
      return cassette_.playing() && cassette_.ear();
    }
    return keyboard_.pressed(sense_key_);
  }
  std::uint8_t acknowledge_interrupt() {
    interrupt_ = false;
    constexpr std::uint8_t kVector = 0x07;
    constexpr std::uint8_t kIndirect = 0x80;
    return indirect_.on() ? kVector | kIndirect : kVector;
  }

  const PortAt port_at_;
  const bool mains_interrupts_;
  const std::uint16_t ram_end_;
  const bool expansion_;
  std::array<std::uint8_t, kAddress + 1> memory_{};

  Link link_;
  Cpu cpu_;
  Cassette cassette_;
  S2650Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain monitor_ram_domain_{"Monitor RAM", std::span(memory_).subspan(kMonitorRam, kRom - kMonitorRam)};
  ByteSpanDomain rom_domain_{"ROM", std::span(memory_).subspan(kRom, kRomSize), false};

  const std::size_t sense_key_;
  const std::size_t interrupt_key_;
  const std::size_t monitor_key_;
  const std::size_t reset_key_;
  const std::size_t indirect_key_;
  std::array<std::size_t, kSwitches> switch_keys_{};
  std::array<boards::Toggle, kSwitches> switches_{};
  boards::Toggle indirect_;

  std::uint8_t user_port_ = 0;
  std::uint8_t tape_port_ = 0;
  std::uint8_t segments_ = 0;
  std::uint8_t digit_ = 0;
  std::uint16_t last_address_ = 0;
  bool flag_ = false;
  bool single_step_ = false;  // the monitor has asked for one instruction
  bool into_monitor_ = false; // before the next instruction
  bool interrupt_ = false;
  bool interrupt_key_held_ = false;
  bool monitor_key_held_ = false;
  bool reset_key_held_ = false;
  std::int64_t running_clocks_ = 0; // in this frame
};

void Link::instruction_start(std::uint16_t address, bool interrupt) {
  machine_->debug_.instruction(address, interrupt);
}
std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
std::uint8_t Link::read_port(int port) { return machine_->read_port(port); }
void Link::write_port(int port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::write_control(std::uint8_t /*value*/) { machine_->write_control(); }
std::uint8_t Link::read_data() { return machine_->read_data(); }
void Link::write_data(std::uint8_t value) { machine_->write_data(value); }
bool Link::sense() { return machine_->sense(); }
void Link::flag_changed(bool level) { machine_->flag_ = level; }
bool Link::interrupt_request() { return machine_->interrupt_; }
std::uint8_t Link::interrupt_vector() { return machine_->acknowledge_interrupt(); }

class Instructor50Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Signetics ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"instructor50",
                                "",
                                "Instructor 50",
                                "Instructor 50",
                                "Vitrine contributors",
                                "Signetics' desktop trainer for the 2650.",
                                "Signetics",
                                1978};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Signetics 2650, 895 kHz", "eight 7-segment digits", "none", "512 bytes to 28K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "instructor50", {{"instructor50", "Instructor 50"}});
      schema.add_enum("ram", "Memory", "The console had 512 bytes; more went on its S-100 connector.", "4096",
                      {{"512", "512 bytes"}, {"4096", "4K"}, {"28672", "28K"}});
      schema.add_enum(
          "port", "User port", "Where programs find the eight switches and lights: a selector's position.", "extended",
          {{"extended", "Extended port 07"}, {"data", "Data port (REDD, WRTD)"}, {"memory", "Memory 0FFF"}});
      schema.add_enum("interrupt", "Interrupts", "", "key",
                      {{"key", "From the INT key"}, {"mains", "From the mains, 60 a second"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"instructor50.use", "USE monitor", true, {{"4930b87d09046113ab172ba3fb31f5e455068ec7", kRomSize, "USE"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Instructor50>(params);
  }
};

} // namespace

const emu::CoreFactory& instructor50_factory() {
  static const Instructor50Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
