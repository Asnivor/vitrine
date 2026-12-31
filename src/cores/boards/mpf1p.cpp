// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/multitech/mpf1p.cpp (BSD-3-Clause, Wilbert Pol, Curt Coder), for the ports' and the keys'
// wiring
// Modifications: written anew as a machine of Vitrine's

// The Micro-Professor MPF-I Plus, or MPF-IP (1983), of Multitech: the MPF-I with twenty characters of a green
// fluorescent display, 49 keys, and in its 8K monitor an editor, an assembler and a disassembler.
//
//   0000-1FFF  U2, the monitor
//   2000-3FFF  U3, a socket for BASIC, Forth or another ROM
//   5000-5FFF  the speech board's ROM; 6000-6FFF the printer's
//   F000-FFFF  4K of RAM
//
//   80-8F  8255: ports A and B and C's bits 0 to 3 the twenty characters and the keys' columns, low; C bit 4 SHIFT, bit
//   5
//          CONTROL, low
//   90-9F  8255: ports A and B the segments, low; port C bits 0 to 2 the keys' rows, low, bit 3 the tape, bit 4 holds
//   the
//          single stepping off, bit 5 the loudspeaker, the tape and the green lamp
//
// See docs/mpf1p.md.

#include "cores/boards/mpf1p.h"

#include "cores/boards/board_machine.h"
#include "cores/boards/mpf_add_ons.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using boards::BoardMachine;
using boards::BoardPanel;
using boards::Colour;
using boards::Drawing;
using boards::MpfAddOns;
using boards::MtpPrinter;
using boards::Point;

constexpr int kFramesASecond = 60;
constexpr int kClockHz = 1'789'773; // half of a television's 3.58 MHz crystal
constexpr int kFrameCycles = kClockHz / kFramesASecond;

constexpr std::size_t kMonitorSize = 0x2000;
constexpr std::size_t kSocketSize = 0x2000;
constexpr std::size_t kBoardRomSize = 0x1000;
constexpr std::size_t kRamSize = 0x1000;
constexpr std::uint16_t kRam = 0xF000;
constexpr std::uint16_t kSocket = 0x2000;
constexpr std::uint16_t kSpeechRom = 0x5000;
constexpr std::uint16_t kPrinterRom = 0x6000;

constexpr std::size_t kCharacters = 20;
constexpr std::uint8_t kShift = 0x10; // the first 8255's port C
constexpr std::uint8_t kControl = 0x20;
constexpr std::uint8_t kTapeIn = 0x08; // the second's
constexpr std::uint8_t kNoBreak = 0x10;
constexpr std::uint8_t kToneOut = 0x20;

// ---- the keys ----

// A key's column is numbered as the character that is lit with it.
MatrixKey key(const char* control, const char* label, int column, int row, const char* host, const char* shifted = "",
              float width = 1.0f, std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = shifted;
  made.line = column;
  made.bit = row;
  made.host = host;
  made.width = width;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr float kWide = 1.6f;
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{key("Key 1", "1", 0, 0, "1", "!"), key("Key 2", "2", 1, 0, "2", "\""), key("Key 3", "3", 2, 0, "3", "#"),
        key("Key 4", "4", 3, 0, "4", "$"), key("Key 5", "5", 4, 0, "5", "%"), key("Key 6", "6", 5, 0, "6", "&"),
        key("Key 7", "7", 6, 0, "7", "'"), key("Key 8", "8", 7, 0, "8", "("), key("Key 9", "9", 8, 0, "9", ")"),
        key("Key 0", "0", 9, 0, "0", "*"), key("Key Reset", "RESET", -1, 0, "F10", "", 1.0f, MatrixKey::kAccent)},
       0.0f},
      {{key("Key Q", "Q", 10, 0, "Q"), key("Key W", "W", 11, 0, "W"), key("Key E", "E", 12, 0, "E"),
        key("Key R", "R", 13, 0, "R"), key("Key T", "T", 14, 0, "T"), key("Key Y", "Y", 15, 0, "Y"),
        key("Key U", "U", 16, 0, "U"), key("Key I", "I", 17, 0, "I", "-"), key("Key O", "O", 18, 0, "O", "="),
        key("Key P", "P", 19, 0, "P", "+")},
       0.25f},
      {{key("Key A", "A", 0, 1, "A"), key("Key S", "S", 1, 1, "S"), key("Key D", "D", 2, 1, "D"),
        key("Key F", "F", 3, 1, "F"), key("Key G", "G", 4, 1, "G"), key("Key H", "H", 5, 1, "H"),
        key("Key J", "J", 6, 1, "J"), key("Key K", "K", 7, 1, "K", "^"), key("Key L", "L", 8, 1, "L", "@"),
        key("Key :", ":", 9, 1, ";", ";")},
       0.35f},
      {{key("Key Z", "Z", 10, 1, "Z"), key("Key X", "X", 11, 1, "X"), key("Key C", "C", 12, 1, "C"),
        key("Key V", "V", 13, 1, "V"), key("Key B", "B", 14, 1, "B"), key("Key N", "N", 15, 1, "N"),
        key("Key M", "M", 16, 1, "M"), key("Key ,", ",", 17, 1, ",", "<"), key("Key .", ".", 18, 1, ".", ">"),
        key("Key ?", "?", 19, 1, "/", "/")},
       0.6f},
      {{key("Key Shift", "SHIFT", -1, 0, "Left Shift, Right Shift", "", kWide, MatrixKey::kShift),
        key("Key Control", "CONTROL", -1, 0, "Left Ctrl", "", kWide, kModifier | MatrixKey::kSticky),
        key("Key Space", " ", 0, 2, "Space", "", kWide), key("Key Left", "\xE2\x86\x90", 1, 2, "Left, Backspace"),
        key("Key Right", "\xE2\x86\x92", 2, 2, "Right, Tab"), key("Key Down", "\xE2\x86\x93", 3, 2, "Down"),
        key("Key Up", "\xE2\x86\x91", 4, 2, "Up"),
        key("Key Enter", "ENTER", 5, 2, "Return, Keypad Enter", "", kWide, kModifier)},
       0.0f},
  };
}

// ---- the display ----

// The segments of the monitor's characters from the space on, as the ports have them, a set bit for one that is lit:
// ports A (a to f and the middle's halves) and B (the upright's halves, right top, left top, right bottom and left
// bottom slopes, point, its tail).
constexpr std::array<std::uint16_t, 64> kShapes = {
    0x0000, 0x0E01, 0x0820, 0x03CE, 0x03ED, 0x3CE4, 0x18DB, 0x0400, 0x1400, 0x2800, 0x3FC0, 0x03C0, 0x2000,
    0x00C0, 0x4000, 0x2400, 0x243F, 0x0300, 0x00DB, 0x00CF, 0x00E6, 0x088D, 0x00FD, 0x0007, 0x00FF, 0x00EF,
    0x1080, 0x2040, 0x2408, 0x00C8, 0x1808, 0x0283, 0x025F, 0x00F7, 0x038F, 0x0039, 0x030F, 0x00F9, 0x00F1,
    0x00BD, 0x00F6, 0x0309, 0x001E, 0x1470, 0x0038, 0x0C36, 0x1836, 0x003F, 0x00F3, 0x103F, 0x10F3, 0x00ED,
    0x0301, 0x003E, 0x2430, 0x3036, 0x3C00, 0x0E00, 0x2409, 0x3000, 0x1800, 0x000F, 0x3200, 0x1480,
};

// ---- the board ----

constexpr int kBoardWidth = 800;
constexpr int kPictureHeight = 1000;
constexpr int kPaperWidth = 480; // beside the board, with the printer
constexpr Colour kBoardGreen{40, 66, 44};
constexpr Colour kTrack{104, 128, 60};
constexpr Colour kPrint{226, 230, 214};
constexpr Colour kPlate{70, 72, 84};

constexpr std::size_t kHaltLamp = 0;
constexpr std::size_t kToneLamp = 1;

void draw_keys(BoardPanel& panel) {
  constexpr double kLeft = 34;
  constexpr double kTop = 640;
  constexpr double kPitchX = 67;
  constexpr double kPitchY = 72;
  constexpr double kCapWidth = 46;
  constexpr double kCapHeight = 34;
  constexpr Colour kCream{238, 206, 142};
  constexpr Colour kInk{34, 32, 34};
  const auto rows = keyboard_rows();
  for (std::size_t row = 0; row < rows.size(); ++row) {
    double x = kLeft + static_cast<double>(rows[row].indent) * kPitchX;
    const double y = kTop + static_cast<double>(row) * kPitchY;
    for (const MatrixKey& source : rows[row].keys) {
      const double width = static_cast<double>(source.width) * kPitchX;
      BoardPanel::Key made;
      made.control = source.control;
      made.x = x;
      made.y = y;
      made.width = width - (kPitchX - kCapWidth);
      made.height = kCapHeight;
      made.cap = kCream;
      made.ink = kInk;
      const std::string_view control = source.control;
      if (control == "Key Reset") {
        made.cap = {164, 74, 26};
        panel.board().text("RESET", {x + kCapWidth / 2, y - 14}, 11, kPrint);
      } else if (control == "Key Left") {
        made.label = "<-";
      } else if (control == "Key Right") {
        made.label = "->";
      } else if (control == "Key Down") {
        made.label = "DN";
      } else if (control == "Key Up") {
        made.label = "UP";
      } else {
        made.label = source.label;
      }
      if (*source.shifted != 0) {
        panel.board().text(source.shifted, {x + kCapWidth / 2, y - 14}, 13, kPrint);
      }
      if (control == "Key G") {
        panel.board().text("BELL", {x + kCapWidth / 2, y - 14}, 11, kPrint);
      }
      panel.add_key(made);
      x += width;
    }
  }
}

// Drawn after a photograph of one.
void draw_board(BoardPanel& panel, bool printer) {
  Drawing& board = panel.board();
  board.box(0, 0, kBoardWidth, kPictureHeight, 0, {206, 204, 200}); // the table it lies on
  board.box(24, 14, kBoardWidth - 48, kPictureHeight - 28, 4, {34, 134, 78});
  board.box(30, 14, kBoardWidth - 60, 420, 0, kBoardGreen);
  for (int track = 0; track < 12; ++track) {
    board.line({150.0 + track * 9, 26}, {150.0 + track * 9, 170}, 2, kTrack);
    board.line({60, 196.0 + track * 5}, {560, 196.0 + track * 5}, 2, kTrack);
    board.line({440.0 + track * 8, 20}, {440.0 + track * 8, 190}, 2, kTrack);
    board.line({60, 356.0 + track * 5}, {740, 356.0 + track * 5}, 2, kTrack);
  }
  board.box(42, 24, 26, 196, 2, {24, 24, 26}); // the bus, and the battery's switch
  for (int pin = 0; pin < 20; ++pin) {
    board.box(47, 29 + pin * 9.6, 4, 4, 0, {190, 190, 186});
    board.box(58, 29 + pin * 9.6, 4, 4, 0, {190, 190, 186});
  }
  board.shaded_box(40, 270, 28, 56, 3, {40, 40, 42}, {16, 16, 18});
  board.box(50, 256, 9, 30, 2, {24, 24, 26});
  board.chip(82, 20, 74, 196, 20, "Z80 CPU");
  board.chip(180, 18, 78, 144, 14, "2764");
  board.box(196, 34, 48, 96, 2, {236, 234, 228});
  board.text("MPF", {220, 66}, 11, {40, 40, 90});
  board.text("V1.1", {220, 88}, 11, {40, 40, 90});
  board.chip(276, 18, 78, 144, 14, "U3");
  board.chip(376, 34, 70, 128, 12, "6116");
  board.chip(466, 34, 70, 128, 12, "6116");
  board.chip(188, 178, 88, 32, 7, "74LS138");
  board.chip(312, 178, 88, 32, 7, "74LS139");
  board.chip(424, 178, 44, 32, 4, "LM393");
  board.chip(78, 232, 88, 34, 7, "74LS90");
  board.chip(184, 226, 88, 34, 7, "74LS04");
  board.chip(296, 226, 88, 34, 7, "74LS74");
  board.chip(410, 230, 88, 34, 7, "74LS139");
  board.chip(82, 292, 250, 60, 20, "8255A");
  board.chip(464, 292, 250, 60, 20, "8255A");
  board.shaded_box(362, 286, 48, 66, 6, {206, 196, 168}, {150, 142, 118});
  board.text("3.6", {386, 316}, 12, {70, 62, 50});
  for (const double x : {92.0, 214.0, 346.0, 482.0, 612.0}) {
    board.chip(x, 384, 90, 30, 7, "uPA80C");
  }
  // the loudspeaker, the display's transformer, its transistors' network, the socket for the power
  board.disc({612, 128}, 56, {150, 146, 128});
  board.disc({612, 128}, 46, {206, 202, 184});
  board.disc({612, 222}, 34, {22, 22, 24});
  board.disc({612, 222}, 24, {232, 232, 228});
  board.text("583", {612, 222}, 13, {40, 40, 42});
  board.box(526, 260, 140, 10, 3, {180, 24, 30});
  board.box(526, 275, 140, 10, 3, {180, 24, 30});
  board.shaded_box(690, 18, 52, 46, 4, {44, 44, 46}, {20, 20, 22});
  board.disc({716, 41}, 11, {190, 190, 188});
  for (int part = 0; part < 6; ++part) {
    board.resistor(484, 172 + part * 13, 38);
    board.resistor(684, 100 + part * 13, 44);
  }
  for (const double y : {196.0, 236.0}) {
    board.capacitor({722, y}, 15);
  }
  board.text("EAR", {566, 24}, 9, kPrint);
  board.text("MIC", {612, 24}, 9, kPrint);
  panel.add_lamp({{590, 52}, 8, {255, 40, 28}});
  panel.add_lamp({{640, 52}, 8, {70, 255, 90}});

  // the hood with the display behind its window
  board.shaded_box(8, 434, kBoardWidth - 16, 150, 12, {46, 46, 48}, {18, 18, 20});
  board.box(40, 462, kBoardWidth - 80, 82, 4, {8, 12, 12});
  for (std::size_t character = 0; character < kCharacters; ++character) {
    BoardPanel::Digit shape;
    shape.centre = {76 + static_cast<double>(character) * 34, 502};
    shape.height = 38;
    shape.colour = {60, 236, 226};
    shape.shape = BoardPanel::Shape::Fourteen;
    panel.add_digit(shape);
  }

  board.shaded_box(12, 594, kBoardWidth - 24, 386, 10, kPlate, {58, 60, 70});
  draw_keys(panel);

  if (printer) { // the paper, coming towards you
    board.box(kBoardWidth, 0, kPaperWidth, kPictureHeight, 0, {58, 52, 46});
    BoardPanel::Raster paper;
    paper.x = kBoardWidth + 24;
    paper.y = 0;
    paper.columns = MtpPrinter::kColumns;
    paper.rows = MtpPrinter::kPaperRows;
    paper.scale_x = 3;
    paper.scale_y = 2;
    paper.ink = {44, 48, 110};
    board.box(kBoardWidth + 6, 0, kPaperWidth - 12, kPictureHeight, 0, paper.paper);
    panel.add_raster(paper);
  }
}

// ---- the machine ----

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Micro-Professor's tapes are WAV or CSW recordings.");
}

std::vector<std::uint8_t> read_rom(const CoreCreateParams& params, const char* id, std::size_t size, const char* what) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error(std::string("The Micro-Professor Plus needs its ") + what + " (" + id +
                             "): see the firmware manager.");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Mpf1p;

struct Link {
  Mpf1p* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

class Mpf1p final : public BoardMachine, private SaveRam {
  using Cpu = devices::Z80<Link>;
  friend Link;

  struct SelectPorts {
    Mpf1p& machine_;
    int ppi_port_a_input() { return 0xFF; }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return machine_.read_shifts(); }
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*value*/, bool /*lower*/, bool /*upper*/) {}
  };
  struct SegmentPorts {
    Mpf1p& machine_;
    int ppi_port_a_input() { return 0xFF; }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return machine_.read_keys(); }
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*value*/, bool /*lower*/, bool /*upper*/) {}
  };

public:
  explicit Mpf1p(const CoreCreateParams& params)
      : BoardMachine({"MPF-IP", "mpf1p", kClockHz, kFrameCycles, kCharacters, static_cast<int>(kCharacters) + 1,
                      kBoardWidth + (params.sync_settings.get_bool("printer") ? kPaperWidth : 0), kPictureHeight,
                      kPlate, kMonitorFrames},
                     keyboard_rows(), {"hex", "txt", "bin"}, read_program),
        link_{this}, cpu_(link_), select_ports_{*this}, segment_ports_{*this}, select_(select_ports_),
        segments_(segment_ports_), cassette_({}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        battery_(params.sync_settings.get_bool("battery")), reset_key_(keyboard_.key_index("Key Reset")), shift_key_(keyboard_.key_index("Key Shift")),
        control_key_(keyboard_.key_index("Key Control")) {
    const SettingsValues& sync = params.sync_settings;
    add_rom(read_rom(params, "mpf1p.monitor", kMonitorSize, "monitor"), 0);
    const std::string socket = sync.get_string("socket");
    if (socket == "basic") {
      add_rom(read_rom(params, "mpf1p.basic", kSocketSize, "BASIC"), kSocket);
    } else if (socket == "forth") {
      add_rom(read_rom(params, "mpf1p.forth", kSocketSize, "Forth"), kSocket);
    }
    if (sync.get_bool("speech")) {
      add_rom(read_rom(params, "mpf1p.speech", kBoardRomSize, "speech board's ROM"), kSpeechRom);
      add_ons_.add_speech(devices::Tms5220::Variant::kTms5220, kClockHz);
    }
    if (sync.get_bool("printer")) {
      add_rom(read_rom(params, "mpf1p.printer", kBoardRomSize, "printer's ROM"), kPrinterRom);
      add_ons_.add_printer(kClockHz);
    }

    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_, add_ons_.has_printer());
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    if (add_ons_.has_printer()) {
      offer<Printer>(add_ons_);
    }
    if (battery_) {
      offer<SaveRam>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    cassette_.sample(input);
    add_ons_.begin_frame();
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      const bool held = add_ons_.tick(synth_, static_cast<int>(sound_time()));
      if (!held && !stopped) {
        cpu_.SetNonMaskableInterrupt(break_);
        cpu_.ExecuteOne();
        count_halted_fetches();
      }
      advance_clock(1);
    }
    add_ons_.end_frame(synth_, frame_cycles_);
    tone_lamp_.end_frame(clock_, frame_cycles_);
    std::array<std::uint8_t, 2> lamps{};
    lamps[kToneLamp] = tone_lamp_.level(0, 0);
    lamps[kHaltLamp] = cpu_.halted ? 255 : 0;
    return end_board_frame(flags, lamps);
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    speaker_.set_volume(volume);
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("mpf1p", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      archive.section("select", 1, [&] { select_.sync_state(archive); });
      archive.section("segments", 1, [&] { segments_.sync_state(archive); });
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      tone_lamp_.sync_state(archive, "tone_lamp");
      add_ons_.sync_state(archive);
      archive.sync("fetches", fetches_);
      archive.sync("halted_cycles", halted_cycles_);
      archive.sync("break", break_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  static constexpr int kMonitorFrames = 150;
  static constexpr int kStepFetches = 5; // from the break line's falling to the NMI

  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return program_or_bytes(image, kRam);
  }
  void add_rom(const std::vector<std::uint8_t>& rom, std::uint16_t address) {
    std::copy(rom.begin(), rom.end(), rom_.begin() + address);
  }

  void draw_rasters(BoardPanel& panel) override {
    if (add_ons_.has_printer()) {
      panel.draw_raster(0, add_ons_.paper());
    }
  }
  // The character that a place shows.
  [[nodiscard]] std::uint8_t digit_shown(std::size_t digit) const override {
    const auto shape = std::ranges::find(kShapes, to_port_order(digits_.visible(digit)));
    constexpr std::uint8_t kFirst = 0x20;
    return shape == kShapes.end() ? std::uint8_t{0x7F}
                                  : static_cast<std::uint8_t>(kFirst + std::distance(kShapes.begin(), shape));
  }

  // ---- power and reset ----
  void power_on() override {
    if (!battery_) {
      ram_.fill(0);
    }
    cpu_.SetNonMaskableInterrupt(false);
    add_ons_.power_on();
    restart_board();
    reset_line();
  }
  void reset_line() override {
    select_.reset();
    segments_.reset();
    cpu_.ResetLine();
    cpu_.FlagI = false;
    add_ons_.reset(synth_, static_cast<int>(sound_time()));
    update_outputs();
  }

  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
  }

  // ---- emu::SaveRam: the battery's ----
  [[nodiscard]] std::string save_ram_name() const override { return "MPF-IP"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {ram_.begin(), ram_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    ram_.fill(0);
    if (data.size() == ram_.size()) {
      std::ranges::copy(data, ram_.begin());
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return address >= kRam ? ram_[address - kRam] : rom_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRam) {
      ram_[address - kRam] = value;
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 8:
      return static_cast<std::uint8_t>(select_.read(port & 3));
    case 9:
      return static_cast<std::uint8_t>(segments_.read(port & 3));
    default:
      return add_ons_.read(port, synth_, static_cast<int>(sound_time()));
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 4) {
    case 8:
      select_.write(port & 3, value);
      update_outputs();
      break;
    case 9:
      segments_.write(port & 3, value);
      update_outputs();
      break;
    default:
      add_ons_.write(port, value, synth_, static_cast<int>(sound_time()));
      break;
    }
  }

  // The characters chosen, which are the keys' columns too, a set bit for each. A port that is still an input lets its
  // lines go high.
  [[nodiscard]] std::uint32_t chosen() const {
    const unsigned a = select_.dir_a_input() ? 0xFFu : static_cast<unsigned>(select_.port_a_bus());
    const unsigned b = select_.dir_b_input() ? 0xFFu : unsigned{select_.port_b_latch()};
    const unsigned c = select_.dir_cl_input() ? 0x0Fu : select_.port_c_latch() & 0x0Fu;
    return ~(a | b << 8 | c << 16) & 0xFFFFFu;
  }
  // The second 8255's port C: high until the monitor has made it an output.
  [[nodiscard]] unsigned controls() const {
    return segments_.dir_cu_input() ? 0xF0u : segments_.port_c_latch() & 0xF0u;
  }
  int read_shifts() {
    return 0xFF & ~((keyboard_.pressed(shift_key_) ? kShift : 0) | (keyboard_.pressed(control_key_) ? kControl : 0));
  }
  int read_keys() {
    polled_ = true;
    const std::uint32_t columns = chosen();
    unsigned rows = 0;
    for (std::size_t column = 0; column < kCharacters; ++column) {
      if (((columns >> column) & 1) != 0) {
        rows |= keyboard_.line(column);
      }
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    return static_cast<int>((~rows & 0xF7) | (tape ? kTapeIn : 0));
  }

  // The panel's segments for the ports' lines, and back: only the slopes are in another order.
  static constexpr std::array<std::uint8_t, 16> kSegmentOf{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 10, 13, 11, 14, 15};
  static std::uint32_t to_segments(unsigned lines) {
    std::uint32_t segments = 0;
    for (std::size_t line = 0; line < kSegmentOf.size(); ++line) {
      segments |= ((lines >> line) & 1) << kSegmentOf[line];
    }
    return segments;
  }
  static std::uint16_t to_port_order(std::uint32_t segments) {
    unsigned lines = 0;
    for (std::size_t line = 0; line < kSegmentOf.size(); ++line) {
      lines |= ((segments >> kSegmentOf[line]) & 1) << line;
    }
    return static_cast<std::uint16_t>(lines);
  }

  void update_outputs() {
    const unsigned a = segments_.dir_a_input() ? 0xFFu : static_cast<unsigned>(segments_.port_a_bus());
    const unsigned b = segments_.dir_b_input() ? 0xFFu : unsigned{segments_.port_b_latch()};
    digits_.show(clock_, chosen(), to_segments(~(a | b << 8) & 0xFFFFu));
    const bool tone = (controls() & kToneOut) != 0;
    speaker_.set_level(synth_, sound_time(), tone);
    tone_lamp_.show(clock_, 1, tone ? 0 : 1);
    cassette_.output(tone);
    if ((controls() & kNoBreak) != 0) {
      fetches_ = 0;
      break_ = false;
    }
  }
  // A halted processor goes on fetching, every four cycles, and the counter goes on counting.
  void count_halted_fetches() {
    if (!cpu_.halted) {
      halted_cycles_ = 0;
    } else if (++halted_cycles_ % 4 == 0) {
      halted_cycles_ = 0;
      count_fetch();
    }
  }
  void count_fetch() {
    if ((controls() & kNoBreak) == 0 && !break_ && ++fetches_ == kStepFetches) {
      break_ = true;
    }
  }

  std::array<std::uint8_t, 0x10000> rom_ = [] {
    std::array<std::uint8_t, 0x10000> empty{};
    empty.fill(0xFF);
    return empty;
  }();
  std::array<std::uint8_t, kRamSize> ram_{};

  Link link_;
  Cpu cpu_;
  SelectPorts select_ports_;
  SegmentPorts segment_ports_;
  devices::Ppi8255<SelectPorts> select_;
  devices::Ppi8255<SegmentPorts> segments_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  boards::LightMeter tone_lamp_{1, 1};
  MpfAddOns add_ons_;
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_).first(kMonitorSize), false};

  const bool battery_;
  const std::size_t reset_key_;
  const std::size_t shift_key_;
  const std::size_t control_key_;
  int halted_cycles_ = 0;
  int fetches_ = 0; // a 74LS90
  bool break_ = false;
  bool reset_key_held_ = false;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->peek(address);
  machine_->count_fetch();
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
std::uint8_t Link::FetchDB() { return 0xFF; }

class Mpf1pFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {
        {"mpf1p", "MPF-IP", "With BASIC in its socket: Control+B starts it.", {{"socket", std::string("basic")}}},
        {"mpf1p-forth", "MPF-IP with Forth", "Control+B starts it.", {{"socket", std::string("forth")}}},
        {"mpf1p-printer",
         "MPF-IP with printer",
         "With the PRT-MPF-IP, on which its assembler and disassembler list.",
         {{"socket", std::string("basic")}, {"printer", SettingValue(true)}}},
        {"mpf1p-speech",
         "MPF-IP with speech",
         "With the SSB-MPF-IP and its talking clock.",
         {{"socket", std::string("basic")}, {"speech", SettingValue(true)}}},
    };
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mpf1p",
                                "",
                                "Micro-Professor MPF-I Plus",
                                "MPF-IP",
                                "Vitrine contributors",
                                "The Micro-Professor with letters: a display of twenty characters, an editor and an "
                                "assembler.",
                                "Multitech",
                                1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 1.79 MHz", "twenty 14-segment characters, green fluorescent",
         "one-bit loudspeaker; TMS5220 on an add-on board", "4K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("socket", "Socket U3", "The ROM at 2000. Control+B starts it.", "basic",
                      {{"empty", "Empty"}, {"basic", "BASIC-MPF-IP"}, {"forth", "FORTH-MPF-IP"}});
      schema.add_bool("printer", "Printer board (PRT-MPF-IP)",
                      "A thermal printer for 20 characters, and the disassembler, in its ROM. Control+P turns the "
                      "printing on and off.",
                      false);
      schema.add_bool("battery", "Battery",
                      "The 3.6 V battery beside the display's chips keeps the 4K of memory while the power is off.",
                      false);
      schema.add_bool("speech", "Speech board (SSB-MPF-IP)", "A TMS5220. G 5000 is a talking clock.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"mpf1p.monitor",
         "Monitor 1.1",
         true,
         {{"a05cf397452fe6a03e1ea9320985654f5910b20f", 0x2000, "mpf-1p_v1.1.u2"}}},
        {"mpf1p.basic", "BASIC-MPF-IP", false, {{"62a15b020be2e95b7b465f96bd63dd6bb1655094", 0x2000, "basic-ip.bin"}}},
        {"mpf1p.forth", "FORTH-MPF-IP", false, {{"4e62817885cb7262557c5da4765e75c371ee81b8", 0x2000, "forth-ip.bin"}}},
        {"mpf1p.printer",
         "PRT-MPF-IP",
         false,
         {{"6a3e7daa7834d67fd572261ed4a9a62c4594fe3f", 0x1000, "prt-ip_v1.1.u5"}}},
        {"mpf1p.speech", "SSB-MPF-IP", false, {{"42a1ce714fe9017cc9c2838757bf072414c752d0", 0x1000, "ssb-mpf_ip.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mpf1p>(params);
  }
};

} // namespace

const emu::CoreFactory& mpf1p_factory() {
  static const Mpf1pFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
