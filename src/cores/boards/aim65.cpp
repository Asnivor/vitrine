// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Rockwell AIM-65 (1977): a 6502 at 1 MHz with a display of twenty characters, a typewriter keyboard and a thermal
// printer, an 8K monitor with an editor and an assembler's front end in it, and sockets for languages in ROM.
//
//   0000-0FFF  RAM (1K or 4K on the board, more on the expansion connector)
//   4000-7FFF  the four sockets of the ROM module
//   A000-A00F  6522, the user's
//   A400-A47F  the 6532's RAM, the monitor's; A480-A49F its ports (the keyboard) and timer
//   A800-A80F  6522, the system's: printer, cassette recorders, teleprinter
//   AC00-AC03  6520: the display. AC04-AC43 is RAM, its text
//   B000-DFFF  sockets Z26, Z25 and Z24: BASIC or another language, and the assembler
//   E000-FFFF  the monitor, Z23 and Z22
//
// Written from Rockwell's AIM 65 User's Guide and Hardware Manual's schematic, with MAME's src/mame/rockwell/aim65.cpp
// (GPL-2.0-or-later, Dirk Best and others) read beside them. No code was taken. See docs/aim65.md.

#include "cores/boards/aim65.h"

#include "cores/boards/aim_printer.h"
#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/io/via6522/via6522.h"
#include "devices/storage/tape/formats/kim_tape/kim_tape.h"
#include "devices/video/dl1416/dl1416.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
using boards::BoardMachine;
using boards::BoardPanel;
using boards::Colour;
using boards::Drawing;
using boards::Point;

constexpr int kClockHz = 1'000'000;
constexpr int kFrameCycles = kClockHz / 60; // there is no video: a frame is what a television's would be

constexpr std::size_t kSocketSize = 0x1000;
constexpr std::size_t kSystemRam = 0x80;
constexpr std::size_t kDisplayRam = 0x40;
constexpr std::uint16_t kModule = 0x4000;
constexpr std::uint16_t kModuleEnd = 0x8000;
constexpr std::uint16_t kInputOutput = 0xA000;
constexpr std::uint16_t kLanguages = 0xB000;
constexpr std::uint16_t kMonitor = 0xE000;
constexpr std::uint16_t kDisplayRamAt = 0xAC04;

constexpr std::uint16_t kProgramCounter = 0xA425; // the monitor's, which G runs from
constexpr std::uint16_t kUsualStart = 0x0200;

constexpr std::size_t kDisplays = 5;
constexpr std::size_t kCharacters = kDisplays * devices::Dl1416::kCharacters;

// The system 6522's port B.
constexpr std::uint8_t kMotor = 0x10;
constexpr std::uint8_t kTape = 0x80;

// ---- the keys ----

MatrixKey key(const char* control, const char* label, const char* shifted, int line, int bit, const char* host,
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = line;
  made.bit = bit;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kShift = MatrixKey::kShift;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key 1", "1", "!", 4, 7, "1", 1.0f, MatrixKey::kPlain),
        key("Key 2", "2", "\"", 5, 6, "2", 1.0f, MatrixKey::kPlain),
        key("Key 3", "3", "#", 4, 6, "3", 1.0f, MatrixKey::kPlain),
        key("Key 4", "4", "$", 5, 5, "4", 1.0f, MatrixKey::kPlain),
        key("Key 5", "5", "%", 4, 5, "5", 1.0f, MatrixKey::kPlain),
        key("Key 6", "6", "&", 5, 4, "6", 1.0f, MatrixKey::kPlain),
        key("Key 7", "7", "'", 4, 4, "7", 1.0f, MatrixKey::kPlain),
        key("Key 8", "8", "(", 5, 3, "8", 1.0f, MatrixKey::kPlain),
        key("Key 9", "9", ")", 4, 3, "9", 1.0f, MatrixKey::kPlain),
        key("Key 0", "0", "", 5, 2, "0", 1.0f, MatrixKey::kPlain),
        key("Key :", ":", "*", 4, 2, "=", 1.0f, MatrixKey::kPlain), key("Key F3", "F3", "^", 5, 7, "'", 1.0f, kAccent),
        key("Key PRINT", "PRINT", "", 2, 1, "End", 1.0f, kModifier)},
       1.1f},
      {{key("Key ESC", "ESC", "", 2, 7, "Tab", 1.3f, kModifier),
        key("Key Q", "Q", "", 3, 7, "Q", 1.0f, MatrixKey::kPlain),
        key("Key W", "W", "", 2, 6, "W", 1.0f, MatrixKey::kPlain),
        key("Key E", "E", "", 3, 6, "E", 1.0f, MatrixKey::kPlain),
        key("Key R", "R", "", 2, 5, "R", 1.0f, MatrixKey::kPlain),
        key("Key T", "T", "", 3, 5, "T", 1.0f, MatrixKey::kPlain),
        key("Key Y", "Y", "", 2, 4, "Y", 1.0f, MatrixKey::kPlain),
        key("Key U", "U", "", 3, 4, "U", 1.0f, MatrixKey::kPlain),
        key("Key I", "I", "", 2, 3, "I", 1.0f, MatrixKey::kPlain),
        key("Key O", "O", "", 3, 3, "O", 1.0f, MatrixKey::kPlain),
        key("Key P", "P", "", 2, 2, "P", 1.0f, MatrixKey::kPlain),
        key("Key -", "-", "=", 3, 2, "-", 1.0f, MatrixKey::kPlain), key("Key F2", "F2", "[", 6, 7, "]", 1.0f, kAccent),
        key("Key RETURN", "RETURN", "", 3, 0, "Return, Keypad Enter", 1.3f, kModifier)},
       0.0f},
      {{key("Key CTRL", "CTRL", "", 4, 0, "Left Ctrl, Right Ctrl", 1.0f, kShift),
        key("Key A", "A", "", 1, 6, "A", 1.0f, MatrixKey::kPlain),
        key("Key S", "S", "", 6, 6, "S", 1.0f, MatrixKey::kPlain),
        key("Key D", "D", "", 1, 5, "D", 1.0f, MatrixKey::kPlain),
        key("Key F", "F", "", 6, 5, "F", 1.0f, MatrixKey::kPlain),
        key("Key G", "G", "", 1, 4, "G", 1.0f, MatrixKey::kPlain),
        key("Key H", "H", "", 6, 4, "H", 1.0f, MatrixKey::kPlain),
        key("Key J", "J", "", 1, 3, "J", 1.0f, MatrixKey::kPlain),
        key("Key K", "K", "", 6, 3, "K", 1.0f, MatrixKey::kPlain),
        key("Key L", "L", "", 1, 2, "L", 1.0f, MatrixKey::kPlain),
        key("Key ;", ";", "+", 6, 2, ";", 1.0f, MatrixKey::kPlain),
        key("Key LF", "LF", "@", 1, 1, "Down", 1.0f, MatrixKey::kPlain),
        key("Key F1", "F1", "]", 7, 7, "[", 1.0f, kAccent),
        key("Key DEL", "DEL", "", 6, 1, "Backspace, Delete", 1.0f, kModifier)},
       0.6f},
      {{key("Key LEFT SHIFT", "SHIFT", "", 5, 0, "Left Shift", 1.5f, kShift),
        key("Key Z", "Z", "", 0, 6, "Z", 1.0f, MatrixKey::kPlain),
        key("Key X", "X", "", 7, 6, "X", 1.0f, MatrixKey::kPlain),
        key("Key C", "C", "", 0, 5, "C", 1.0f, MatrixKey::kPlain),
        key("Key V", "V", "", 7, 5, "V", 1.0f, MatrixKey::kPlain),
        key("Key B", "B", "", 0, 4, "B", 1.0f, MatrixKey::kPlain),
        key("Key N", "N", "", 7, 4, "N", 1.0f, MatrixKey::kPlain),
        key("Key M", "M", "", 0, 3, "M", 1.0f, MatrixKey::kPlain),
        key("Key ,", ",", "<", 7, 3, ",", 1.0f, MatrixKey::kPlain),
        key("Key .", ".", ">", 0, 2, ".", 1.0f, MatrixKey::kPlain),
        key("Key /", "/", "?", 7, 2, "/", 1.0f, MatrixKey::kPlain),
        key("Key RIGHT SHIFT", "SHIFT", "", 6, 0, "Right Shift", 1.5f, kShift)},
       0.6f},
      {{key("Key SPACE", "", "", 0, 0, "Space", 7.6f), key("Switch STEP", "STEP", "", -1, 0, "Home", 1.4f, kModifier),
        key("Key RESET", "RESET", "", -1, 0, "Insert", 1.4f, kAccent)},
       3.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 1200;
constexpr int kPictureHeight = 1040;
constexpr Colour kBoardGreen{30, 96, 60};
constexpr Colour kTrack{42, 124, 80};
constexpr Colour kPrint{224, 230, 222};
constexpr int kKeyboardTop = 690;

void draw_keyboard(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.box(0, kKeyboardTop - 8, kPictureWidth, kPictureHeight - kKeyboardTop + 8, 0, {24, 26, 26});
  board.box(16, kKeyboardTop + 4, kPictureWidth - 32, kPictureHeight - kKeyboardTop - 20, 8, {58, 44, 40});
  constexpr double kPitch = 80;
  constexpr double kGap = 8;
  constexpr double kKeyHeight = 54;
  const auto rows = keyboard_rows();
  for (std::size_t row = 0; row < rows.size(); ++row) {
    double x = 34 + static_cast<double>(rows[row].indent) * kPitch;
    for (const MatrixKey& source : rows[row].keys) {
      BoardPanel::Key made;
      made.control = source.control;
      made.label = source.label;
      made.second = source.shifted;
      made.x = x;
      made.y = kKeyboardTop + 18 + static_cast<double>(row) * 63;
      made.width = static_cast<double>(source.width) * kPitch - kGap;
      made.height = kKeyHeight;
      made.label_height = 20;
      made.cap = {232, 228, 212};
      made.ink = {36, 34, 32};
      x += static_cast<double>(source.width) * kPitch;
      if (made.control == "Switch STEP") {
        made.kind = BoardPanel::Key::Kind::Slide;
        made.y += 20;
        made.height = 30;
        board.text("RUN", {made.x + 28, made.y - 10}, 10, kPrint);
        board.text("STEP", {made.x + made.width - 28, made.y - 10}, 10, kPrint);
      } else if (made.control == "Key RESET") {
        made.cap = {176, 52, 44};
      }
      panel.add_key(made);
    }
  }
}

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  for (int bundle = 0; bundle < 3; ++bundle) {
    const double y = 250 + bundle * 130;
    board.tracks({40, y}, {1160, y + 40}, 6, 9, kTrack);
  }
  for (const double left : {70.0, 640.0}) { // the application and expansion connectors, at the back
    for (int finger = 0; finger < 22; ++finger) {
      const double x = left + finger * 14;
      board.box(x, 0, 8.5, 30, 1, {206, 170, 84});
      board.line({x + 4, 30}, {x + 4, 56}, 3, kTrack);
    }
  }
  // the printer, its paper coming up over the back
  board.shaded_box(60, 60, 330, 330, 8, {58, 60, 64}, {34, 36, 40});
  BoardPanel::Raster paper;
  paper.x = 105;
  paper.y = 72;
  paper.columns = boards::AimPrinter::kColumns;
  paper.rows = boards::AimPrinter::kPaperRows;
  paper.scale_x = 2;
  paper.scale_y = 2;
  board.box(paper.x - 12, 60, 264, 256, 0, paper.paper);
  panel.add_raster(paper);
  board.shaded_box(74, 314, 302, 26, 4, {120, 122, 126}, {70, 72, 76}); // the bar that it tears on
  board.disc({72, 362}, 14, {90, 92, 96});
  board.text("20 COLUMN PRINTER", {225, 366}, 12, {180, 182, 184});

  // the processor and its ports; the sockets
  board.chip(430, 70, 300, 74, 20, "R6502 Z9");
  board.chip(430, 164, 300, 74, 20, "R6522 Z1");
  board.chip(430, 258, 300, 74, 20, "R6522 Z32");
  board.chip(430, 352, 300, 74, 20, "R6532 Z33");
  const std::array<const char*, 5> sockets{"Z26", "Z25", "Z24", "Z23 MONITOR", "Z22 MONITOR"};
  for (std::size_t socket = 0; socket < sockets.size(); ++socket) {
    board.chip(770, 70 + static_cast<double>(socket) * 74, 180, 54, 12, sockets[socket]);
  }
  for (int chip = 0; chip < 8; ++chip) {
    board.chip(985 + (chip % 4) * 46, 78 + (chip / 4) * 134, 32, 112, 9, "");
  }
  for (int chip = 0; chip < 4; ++chip) {
    board.chip(985 + (chip % 2) * 94, 350 + (chip / 2) * 44, 80, 30, 7, "");
  }
  for (int row = 0; row < 3; ++row) {
    board.resistor(84, 418 + row * 18, 70);
    board.resistor(180, 418 + row * 18, 70);
  }
  board.capacitor({300, 430}, 18);
  board.capacitor({350, 430}, 18);
  board.text("ROCKWELL", {1060, 452}, 13, kPrint);
  board.text("AIM 65", {830, 452}, 24, kPrint);

  // the five displays of four characters
  board.box(60, 480, 1080, 176, 6, {16, 16, 18});
  for (std::size_t display = 0; display < kDisplays; ++display) {
    const double left = 74 + static_cast<double>(display) * 211;
    board.shaded_box(left, 492, 207, 152, 4, {56, 10, 14}, {34, 5, 9});
    for (std::size_t character = 0; character < devices::Dl1416::kCharacters; ++character) {
      BoardPanel::Digit digit;
      digit.centre = {left + 31 + static_cast<double>(character) * 49, 568};
      digit.height = 66;
      digit.shape = BoardPanel::Shape::Sixteen;
      panel.add_digit(digit);
    }
  }
  draw_keyboard(panel);
}

// ---- the machine ----

class Aim65;

struct Link {
  Aim65* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The AIM 65's tapes are WAV or CSW recordings. A .kim file goes in the program slot.");
}

// A ROM that can be in a socket from the start.
struct SocketRom {
  const char* option;
  const char* firmware;
  std::uint16_t address;
};
constexpr std::array kSocketRoms = {
    SocketRom{"basic", "aim65.basic_b000", 0xB000},
    SocketRom{"basic", "aim65.basic_c000", 0xC000},
    SocketRom{"assembler", "aim65.assembler", 0xD000},
    SocketRom{"basic_assembler", "aim65.basic_b000", 0xB000},
    SocketRom{"basic_assembler", "aim65.basic_c000", 0xC000},
    SocketRom{"basic_assembler", "aim65.assembler", 0xD000},
    SocketRom{"forth", "aim65.forth_b000", 0xB000},
    SocketRom{"forth", "aim65.forth_c000", 0xC000},
    SocketRom{"pl65", "aim65.pl65_b000", 0xB000},
    SocketRom{"pl65", "aim65.pl65_c000", 0xC000},
    SocketRom{"pascal", "aim65.pascal_b000", 0xB000},
    SocketRom{"pascal", "aim65.pascal_4000", 0x4000},
    SocketRom{"pascal", "aim65.pascal_5000", 0x5000},
    SocketRom{"pascal", "aim65.pascal_6000", 0x6000},
    SocketRom{"pascal", "aim65.pascal_7000", 0x7000},
};

class Aim65 final : public BoardMachine, private Printer {
  using Cpu = devices::M6502<Link>;
  friend Link;

public:
  explicit Aim65(const CoreCreateParams& params)
      : BoardMachine(
            {"AIM-65", "aim65", kClockHz, kFrameCycles, kCharacters, 1, kPictureWidth, kPictureHeight, kBoardGreen},
            keyboard_rows(), {"hex", "ptp", "txt", "kim", "bin", "prg"}, read_program),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024), link_{this},
        cpu_(link_, devices::M6502Variant::Nmos6502), cassette_({}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_)), reset_key_(keyboard_.key_index("Key RESET")),
        step_key_(keyboard_.key_index("Switch STEP")),
        rom_slots_{rom_slot(0, "z26", "ROM in Z26 (from B000)"), rom_slot(1, "z25", "ROM in Z25 (from C000)"),
                   rom_slot(2, "z24", "ROM in Z24 (from D000)"), rom_slot(3, "module", "ROM module (from 4000)")} {
    built_in_.fill(0xFF);
    const std::string monitor = params.sync_settings.get_string("model");
    load_rom(params, "aim65.mon_e000", kMonitor, true);
    load_rom(params, monitor == "pc100" ? "aim65.pc100_f000" : "aim65.mon_f000", kMonitor + 0x1000, true);
    const std::string option = params.sync_settings.get_string("rom");
    for (const SocketRom& rom : kSocketRoms) {
      if (option == rom.option) {
        load_rom(params, rom.firmware, rom.address, true);
      }
    }
    rom_ = built_in_;
    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    for (ImageSlot& slot : rom_slots_) {
      bay_.attach(slot);
    }
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(system_ram_domain_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(*this);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (roms_changed_) {
      roms_changed_ = false;
      power_on(); // sockets are filled with the power off
    }
    begin_board_frame(input);
    printer_.begin_frame();
    cassette_.sample(input);
    if (step_.sample(keyboard_.pressed(step_key_))) {
      set_switch("Switch STEP", step_.on());
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < kFrameCycles) {
      const bool tape = !cassette_.playing() || cassette_.ear();
      drive_pins(tape);
      user_via_.phi2_leading();
      system_via_.phi2_leading();
      riot_.tick();
      if (!stopped) {
        cpu_.set_irq(user_via_.irq() || system_via_.irq() || riot_.irq());
        debug_.tick();
        // In STEP, each instruction fetched from outside the ports and the ROMs ends in the monitor's tracing.
        cpu_.set_nmi(step_.on() && cpu_.sync() && cpu_.address() < kInputOutput);
      }
      drive_pins(tape);
      user_via_.phi2_trailing();
      system_via_.phi2_trailing();
      const std::uint8_t port_b = system_via_.b.p;
      const bool tape_in = system_via_.a.c2 != 0; // CA2 turns the recorder's line round
      cassette_.motor((port_b & kMotor) != 0);
      cassette_.output(!tape_in && (system_via_.b.ddr & kTape) != 0 && (port_b & kTape) != 0);
      const unsigned elements =
          (system_via_.a.p & system_via_.a.ddr) | (static_cast<unsigned>(port_b & system_via_.b.ddr & 0x03) << 8);
      printer_.tick(system_via_.b.c2 == 0, elements);
      advance_clock(1);
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    for (ImageSlot& slot : rom_slots_) {
      slot.sync_state(archive);
    }
    archive.section("aim65", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("system_ram", std::span(system_ram_));
      archive.sync_array("display_ram", std::span(display_ram_));
      cpu_.sync_state(archive);
      archive.section("user_via", 1, [&] { user_via_.sync_state(archive); });
      archive.section("system_via", 1, [&] { system_via_.sync_state(archive); });
      archive.section("pia", 1, [&] { pia_.sync_state(archive); });
      riot_.sync_state(archive, "6532");
      for (devices::Dl1416& display : displays_) {
        display.sync_state(archive, "dl1416");
      }
      printer_.sync_state(archive);
      cassette_.sync_state(archive);
      step_.sync_state(archive, "step");
      archive.sync("reset_key_held", reset_key_held_);
      archive.sync("roms_changed", roms_changed_);
    });
    set_switch("Switch STEP", step_.on());
  }

private:
  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] int dot_width() const override { return boards::AimPrinter::kColumns; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return printer_.printed(); }

  void draw_rasters(BoardPanel& panel) override { panel.draw_raster(0, printer_.paper()); }
  [[nodiscard]] std::uint8_t digit_shown(std::size_t digit) const override {
    return displays_[digit / devices::Dl1416::kCharacters].code(digit % devices::Dl1416::kCharacters);
  }

  // ---- ROMs and programs ----
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    if (devices::is_kim_tape(image)) {
      const devices::KimTape tape = devices::read_kim_file(image);
      Program program;
      program.blocks.push_back({tape.address, tape.data});
      check_program(program);
      return program;
    }
    return program_or_bytes(image, kUsualStart);
  }

  void load_rom(const CoreCreateParams& params, const std::string& id, std::uint16_t address, bool required) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (rom && rom->size() == kSocketSize) {
      std::copy(rom->begin(), rom->end(), built_in_.begin() + address);
    } else if (required) {
      throw std::runtime_error("The AIM-65 needs its firmware (" + id + "): see the firmware manager.");
    }
  }

  // A slot whose file goes into the sockets from its own on, over what the settings put there.
  struct Sockets {
    std::uint16_t address;
    std::uint16_t end;
    const char* extension;
  };
  static constexpr std::size_t kRomSlots = 4;
  static constexpr std::array<Sockets, kRomSlots> kRomSockets = {
      {{0xB000, kMonitor, "z26"}, {0xC000, kMonitor, "z25"}, {0xD000, kMonitor, "z24"}, {kModule, kModuleEnd, "z12"}}};

  ImageSlot rom_slot(std::size_t slot, const char* id, const char* name) {
    const Sockets& sockets = kRomSockets[slot];
    const std::size_t room = static_cast<std::size_t>(sockets.end - sockets.address);
    return {{id, name, {sockets.extension, "rom"}, false},
            [room](std::span<const std::uint8_t> image, const std::string& /*name*/) {
              if (image.empty() || image.size() > room) {
                throw std::runtime_error("There is room for " + std::to_string(room / 1024) + "K of ROM from there.");
              }
            },
            [this, slot](std::span<const std::uint8_t> image, const std::string& /*name*/, bool restored) {
              slot_roms_[slot].assign(image.begin(), image.end());
              rom_ = built_in_;
              for (std::size_t each = 0; each < kRomSlots; ++each) {
                std::copy(slot_roms_[each].begin(), slot_roms_[each].end(), rom_.begin() + kRomSockets[each].address);
              }
              roms_changed_ = !restored;
            }};
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    system_ram_.fill(0);
    display_ram_.fill(0);
    displays_ = {};
    printer_.clear();
    step_.set(false);
    set_switch("Switch STEP", false);
    cpu_.power_on();
    restart_board();
    reset_line();
  }
  void reset_line() override {
    user_via_.reset();
    system_via_.reset();
    pia_.reset();
    riot_.reset();
    cpu_.reset_now();
    update_displays();
  }

  // The program's bytes, and its start where the monitor keeps the PC: G runs it.
  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    poke(kProgramCounter, static_cast<std::uint8_t>(start & 0xFF));
    poke(kProgramCounter + 1, static_cast<std::uint8_t>(start >> 8));
  }

  // ---- memory ----
  static bool in_system_ram(std::uint16_t address) { return address >= 0xA400 && address < 0xA400 + kSystemRam; }
  static bool in_display_ram(std::uint16_t address) {
    return address >= kDisplayRamAt && address < kDisplayRamAt + kDisplayRam;
  }
  static bool in_ports(std::uint16_t address) { return address >= kInputOutput && address < kLanguages; }
  static bool in_riot(std::uint16_t address) { return address >= 0xA480 && address < 0xA4A0; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size() && !in_ports(address)) {
      return ram_[address];
    }
    if (!in_ports(address)) {
      return rom_[address];
    }
    if (in_system_ram(address)) {
      return system_ram_[address - 0xA400];
    }
    if (in_display_ram(address)) {
      return display_ram_[address - kDisplayRamAt];
    }
    if (in_riot(address)) {
      return riot_.peek(static_cast<std::uint8_t>(address & 0x1F));
    }
    switch (address & 0xFC00) {
    case 0xA000:
      return user_via_.peek(address & 0x0F);
    case 0xA800:
      return system_via_.peek(address & 0x0F);
    default:
      return address >= 0xAC00 && address < kDisplayRamAt ? pia_.read(address & 0x03) : 0xFF;
    }
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (in_system_ram(address)) {
      system_ram_[address - 0xA400] = value;
    } else if (in_display_ram(address)) {
      display_ram_[address - kDisplayRamAt] = value;
    }
  }

  std::uint8_t read_memory(std::uint16_t address) {
    debug_.ram_access(address, false);
    if (!in_ports(address)) {
      return peek(address);
    }
    if (in_riot(address)) {
      update_keys();
      return riot_.read(static_cast<std::uint8_t>(address & 0x1F));
    }
    switch (address & 0xFC00) {
    case 0xA000:
      return user_via_.read(address & 0x0F);
    case 0xA800:
      return system_via_.read(address & 0x0F);
    default:
      return peek(address);
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    debug_.ram_access(address, true);
    if (!in_ports(address) || in_system_ram(address) || in_display_ram(address)) {
      poke(address, value);
      return;
    }
    if (in_riot(address)) {
      riot_.write(static_cast<std::uint8_t>(address & 0x1F), value);
    } else if ((address & 0xFC00) == 0xA000) {
      user_via_.write(address & 0x0F, value);
    } else if ((address & 0xFC00) == 0xA800) {
      system_via_.write(address & 0x0F, value);
    } else if (address >= 0xAC00 && address < kDisplayRamAt) {
      pia_.write(address & 0x03, value);
      update_displays();
    } else {
      return;
    }
    debug_.port_write(address, value);
  }

  // ---- the ports ----
  void drive_pins(bool tape) {
    if (!tape) {
      system_via_.b.p &= static_cast<std::uint8_t>(~kTape);
    }
    system_via_.a.c1 = printer_.strobe() ? 1 : 0;
    system_via_.b.c1 = printer_.start() ? 1 : 0;
  }
  void update_keys() {
    constexpr std::size_t kLines = 8;
    const std::uint8_t selected = riot_.port_a();
    unsigned down = 0;
    for (std::size_t line = 0; line < kLines; ++line) {
      if (((selected >> line) & 1) == 0) {
        polled_ = true;
        down |= keyboard_.line(line);
      }
    }
    riot_.set_port_b(static_cast<std::uint8_t>(~down));
  }
  void update_displays() {
    const std::uint8_t control = pia_.a_output();
    const std::uint8_t data = pia_.b_output();
    for (std::size_t display = 0; display < kDisplays; ++display) {
      const bool select = ((control >> (2 + display)) & 1) != 0;
      displays_[display].set_pins(control & 0x03, data & 0x7F, select, (control & 0x80) != 0, (data & 0x80) != 0);
      for (std::size_t character = 0; character < devices::Dl1416::kCharacters; ++character) {
        digits_.hold(display * devices::Dl1416::kCharacters + character, displays_[display].segments(character));
      }
    }
  }

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kSystemRam> system_ram_{};
  std::array<std::uint8_t, kDisplayRam> display_ram_{};
  std::array<std::uint8_t, 0x10000> built_in_{}; // the sockets as the settings fill them, by address
  std::array<std::uint8_t, 0x10000> rom_{};      // and with the slots' files over them

  Link link_;
  Cpu cpu_;
  devices::Via6522 user_via_;
  devices::Via6522 system_via_;
  devices::Mc6821 pia_;
  devices::Mos6530 riot_{devices::Mos6530::Part::Riot6532};
  std::array<devices::Dl1416, kDisplays> displays_{};
  boards::AimPrinter printer_;
  Cassette cassette_;
  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain system_ram_domain_{"6532 RAM", std::span(system_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_).subspan(kLanguages), false};

  const std::size_t reset_key_;
  const std::size_t step_key_;
  boards::Toggle step_;
  bool reset_key_held_ = false;
  bool roms_changed_ = false;
  std::array<std::vector<std::uint8_t>, kRomSlots> slot_roms_{}; // the slots' files
  std::array<ImageSlot, kRomSlots> rom_slots_;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }

class Aim65Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "");
    list.push_back({"aim65-basic",
                    "Rockwell AIM 65 with BASIC",
                    "Microsoft's BASIC in its sockets: press 5 to start it.",
                    {{"model", std::string("aim65")}, {"rom", std::string("basic")}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"aim65",
                                "",
                                "AIM 65",
                                "AIM 65",
                                "Vitrine contributors",
                                "A 6502 board with a full keyboard, a twenty-character display and a printer, made for "
                                "engineers and laboratories.",
                                "Rockwell",
                                1977};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502 (Rockwell R6502), 1 MHz", "twenty 16-segment characters, 20-column printer", "none", "1K to 32K",
         "cassette, ROM sockets"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "aim65", {{"aim65", "Rockwell AIM 65"}, {"pc100", "Siemens PC100"}});
      schema.add_enum("ram", "Memory", "1K or 4K on the board; 16K or 32K with an expansion board.", "4",
                      {{"1", "1K"}, {"4", "4K"}, {"16", "16K"}, {"32", "32K"}});
      schema.add_enum("rom", "ROM sockets", "What is in the sockets at B000 to DFFF, and in the ROM module.", "empty",
                      {{"empty", "Empty"},
                       {"basic", "BASIC (key 5)"},
                       {"assembler", "Assembler (key N)"},
                       {"basic_assembler", "BASIC and assembler"},
                       {"forth", "FORTH (key 5)"},
                       {"pl65", "PL/65 (key 5)"},
                       {"pascal", "Instant Pascal (key 5)"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const char* id, const char* label, bool required, const char* sha1) {
        list.push_back({id, label, required, {{sha1, kSocketSize, label}}});
      };
      add("aim65.mon_e000", "Monitor, Z23", true, "78e38601edf6bfc787b58750555a636b0cf74c5c");
      add("aim65.mon_f000", "Monitor, Z22", true, "e5b5ddd4cd43cce073a718ee4ba5221f2bc84eaf");
      add("aim65.pc100_f000", "Siemens PC100 monitor, Z22", false, "3b9bee24a00cf23b7b50cee97ccc12e3fa9da1ea");
      add("aim65.basic_b000", "BASIC 1.1, Z26", false, "f5ce0126cb594a565e730973fd140d03c298cefa");
      add("aim65.basic_c000", "BASIC 1.1, Z25", false, "4bbdb28d332429825adea0266ed9192786d9e392");
      add("aim65.assembler", "Assembler, Z24", false, "483e92b57d64be51643a9f6490521a8572aa2f68");
      add("aim65.forth_b000", "FORTH 1.3, Z26", false, "42a2e8c86829a2fe48090e6665ff9fe25b12b070");
      add("aim65.forth_c000", "FORTH 1.3, Z25", false, "dd2a1613e435c833634100cf4a22c6cff70c7a26");
      add("aim65.pl65_b000", "PL/65 1.0, Z26", false, "6df5e3125bebefac80d51d9337555f54bdf0d8ea");
      add("aim65.pl65_c000", "PL/65 1.0, Z25", false, "e937c54ed109401f796640cd45b27dfefb76667e");
      add("aim65.pascal_b000", "Instant Pascal 1.0, Z26", false, "fd4c28675920d464ca3e97578c2fd9536299bf44");
      add("aim65.pascal_4000", "Instant Pascal 1.0, Z12", false, "a0c08648af48d766e53b04cc04bbfa3502b85beb");
      add("aim65.pascal_5000", "Instant Pascal 1.0, Z13", false, "fd9e549d8c3e14ec1ba22e87260b65d38f9a3be5");
      add("aim65.pascal_6000", "Instant Pascal 1.0, Z14", false, "9b5737625a54b041dfd432fff3dafef6e80ce640");
      add("aim65.pascal_7000", "Instant Pascal 1.0, Z15", false, "68fd30893e05d1ea7f0a0cf497470506e8b94cbe");
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Aim65>(params);
  }
};

} // namespace

const emu::CoreFactory& aim65_factory() {
  static const Aim65Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
