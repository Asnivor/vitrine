// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/mame/multitech/mpf1.cpp (BSD-3-Clause, Wilbert Pol, Curt Coder) and
// src/devices/bus/multitech/mpf1/{prt,sgb,ssb}.cpp (BSD-3-Clause, Nigel Barnes), for the ports', the keys' and the
// add-on boards' wiring
// Modifications: written anew as a machine of Vitrine's

// The Micro-Professor MPF-I (1981) of Multitech, later Acer: a Z80 at 1.79 MHz in a case like a book, with six digits
// and 36 keys, to learn the Z80's machine code on.
//
//   0000-0FFF  U6, the monitor: 2K, or in the MPF-IB 4K with a BASIC in the upper half
//   1800-1FFF  U8, 2K of RAM
//   2000-2FFF  U7, a socket for another ROM or 2K more of RAM
//   5000-5FFF  the speech board's ROM; 6000-6FFF the printer's; C000-CFFF the sound board's
//
//   00-3F  8255: port A bits 0 to 5 the keys' rows, bit 6 the user's key, bit 7 the tape; port B the segments; port C
//          bits 0 to 5 the digits (lit when high) and the keys' columns (read when low), bit 6 holds the single
//          stepping off, bit 7 the loudspeaker, the tape and the TONE lamp
//   40-7F  CTC, 80-BF PIO, both for the user
//   C1-C3  the sound board's AY-3-8910; CA, CB the printer; FE the speech board's TMS5200
//
// With PC6 low, a counter lets the fifth instruction fetch after it pull NMI: how the monitor steps a program.
//
// See docs/mpf1.md.

#include "cores/boards/mpf1.h"

#include "cores/boards/board_machine.h"
#include "cores/boards/mtp_printer.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/tms5220/tms5220_clocked.h"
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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using boards::BoardMachine;
using boards::BoardPanel;
using boards::Colour;
using boards::Drawing;
using boards::MtpPrinter;
using boards::Point;

constexpr int kFramesASecond = 60;
constexpr int kClockHz = 1'789'773; // half of a television's 3.58 MHz crystal
constexpr int kFrameCycles = kClockHz / kFramesASecond;
constexpr int kSpeechHz = 640'000;

constexpr std::size_t kMonitorSize = 0x1000;
constexpr std::size_t kBoardRomSize = 0x1000;
constexpr std::size_t kRamSize = 0x800;
constexpr std::uint16_t kRam = 0x1800;
constexpr std::uint16_t kSocket = 0x2000;
constexpr std::uint16_t kSpeechRom = 0x5000;
constexpr std::uint16_t kPrinterRom = 0x6000;
constexpr std::uint16_t kSoundRom = 0xC000;

constexpr std::uint16_t kProgramCounter = 0x1FDC; // the monitor's, which the PC key shows and GO starts at

constexpr std::size_t kDigits = 6;
constexpr std::uint8_t kTapeIn = 0x80;
constexpr std::uint8_t kUserKey = 0x40;
constexpr std::uint8_t kNoBreak = 0x40;
constexpr std::uint8_t kToneOut = 0x80;

// ---- the keys ----

// A key's column is numbered as port C's bit, 0 at the right-hand digit.
MatrixKey key(const char* control, const char* label, int column, int row, const char* host, const char* second = "",
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = second;
  made.line = column;
  made.bit = row;
  made.host = host;
  made.look = look;
  return made;
}

// `basic`: the words of the MPF-IB's keys, printed on the overlay that came with it, instead of the registers.
std::vector<MatrixRow> keyboard_rows(bool basic) {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  const auto word = [basic](const char* in_basic, const char* in_monitor = "") {
    return basic ? in_basic : in_monitor;
  };
  return {
      {{key("Key RS", "RS", -1, 0, "Backspace", "", kAccent),
        key("Key MOVE", "MOVE", 5, 5, "V", word("DEL"), kModifier),
        key("Key INS", "INS", 5, 4, "Insert, I", word("CLR"), kModifier),
        key("Key SBR", "SBR", 5, 0, "K", word("FOR"), kModifier), key("Key PC", "PC", 4, 1, "P", word("TO"), kModifier),
        key("Key C", "C", 3, 3, "C", word("NEXT", "SZ.H")), key("Key D", "D", 2, 3, "D", word("PRINT", ".PNC")),
        key("Key E", "E", 1, 3, "E", word("INPUT", "SZ.H'")), key("Key F", "F", 0, 3, "F", word("LET", ".PNC'"))},
       0.0f},
      {{key("Key MONI", "MONI", -1, 0, "M", "", kModifier),
        key("Key RELA", "RELA", 4, 5, "L", word("GOSUB"), kModifier),
        key("Key DEL", "DEL", 4, 4, "Delete, X", word("RET"), kModifier),
        key("Key CBR", "CBR", 4, 0, "J", word("IF"), kModifier),
        key("Key REG", "REG", 4, 2, "R", word("THEN"), kModifier),
        key("Key 8", "8", 3, 2, "8, Keypad 8", word("M", "IX")),
        key("Key 9", "9", 2, 2, "9, Keypad 9", word("P", "IY")), key("Key A", "A", 1, 2, "A", word("CALL", "SP")),
        key("Key B", "B", 0, 2, "B", word("STOP", "I.IF"))},
       0.0f},
      {{key("Key INTR", "INTR", -1, 0, "N", "", kModifier),
        key("Key TAPE WR", "TAPE WR", 3, 5, "W", word("SAVE"), kModifier),
        key("Key STEP", "STEP", 2, 4, "S", word("CONT"), kModifier),
        key("Key -", "-", 5, 1, "Down, -, Keypad -", word("LIST"), kModifier),
        key("Key DATA", "DATA", 5, 2, "Right, Keypad .", word("NEW"), kModifier),
        key("Key 4", "4", 3, 1, "4, Keypad 4", word("**", "AF'")),
        key("Key 5", "5", 2, 1, "5, Keypad 5", word("=", "BC'")),
        key("Key 6", "6", 1, 1, "6, Keypad 6", word("<", "DE'")),
        key("Key 7", "7", 0, 1, "7, Keypad 7", word(">", "HL'"))},
       0.0f},
      {{key("Key USER", "USER KEY", -1, 0, "Left Shift, Right Shift, U", word("SHIFT"), kModifier),
        key("Key TAPE RD", "TAPE RD", 2, 5, "T", word("LOAD"), kModifier),
        key("Key GO", "GO", 3, 4, "Return, G, Keypad Enter", word("RUN"), kModifier),
        key("Key +", "+", 5, 3, "Up, Space, Keypad Plus", word("ENTER"), kModifier),
        key("Key ADDR", "ADDR", 4, 3, "Left, Keypad *", word("GOTO"), kModifier),
        key("Key 0", "0", 3, 0, "0, Keypad 0", word("+", "AF")),
        key("Key 1", "1", 2, 0, "1, Keypad 1", word("-", "BC")),
        key("Key 2", "2", 1, 0, "2, Keypad 2", word("*", "DE")),
        key("Key 3", "3", 0, 0, "3, Keypad 3", word("/", "HL"))},
       0.0f},
  };
}

// ---- the board ----

constexpr int kBoardWidth = 768;
constexpr int kPictureHeight = 1040;
constexpr int kPaperWidth = 480; // beside the board, with the printer
constexpr Colour kCase{226, 222, 206};
constexpr Colour kBoardGreen{36, 78, 52};
constexpr Colour kTrack{58, 108, 74};
constexpr Colour kPrint{230, 234, 226};

constexpr std::size_t kToneLamp = 0;
constexpr std::size_t kHaltLamp = 1;

// Placed as in the User's Manual's drawing of the board (1.3).
void draw_board(BoardPanel& panel, bool version_b, bool printer) {
  Drawing& board = panel.board();
  board.box(0, 0, kBoardWidth, kPictureHeight, 26, kCase);
  board.shaded_box(14, 14, kBoardWidth - 28, kPictureHeight - 28, 14, {206, 202, 186}, {238, 234, 220});
  board.box(26, 26, kBoardWidth - 52, kPictureHeight - 52, 3, kBoardGreen);
  for (int track = 0; track < 9; ++track) {
    const double x = 122 + track * 7;
    board.line({x, 40}, {x, 560}, 2, kTrack);
    const double y = 306 + track * 6;
    board.line({120, y}, {560, y}, 2, kTrack);
    board.line({440.0 + track * 8, 60}, {440.0 + track * 8, 560}, 2, kTrack);
  }
  // the two headers at the left, the jumper
  for (const double top : {74.0, 334.0}) {
    board.box(34, top, 26, 226, 2, {24, 24, 26});
    for (int pin = 0; pin < 20; ++pin) {
      board.box(39, top + 6 + pin * 11, 4, 4, 0, {206, 178, 100});
      board.box(50, top + 6 + pin * 11, 4, 4, 0, {206, 178, 100});
    }
  }
  board.text("Z80 CPU BUS", {92, 60}, 8, kPrint);
  board.text("PIO CTC I/O BUS", {104, 322}, 7, kPrint);

  board.chip(76, 72, 76, 228, 20, "Z80 CPU");
  board.chip(76, 334, 76, 228, 20, "Z80 PIO");
  board.chip(222, 66, 34, 68, 7, "74LS74");
  board.chip(326, 66, 34, 68, 7, "74LS14");
  board.chip(424, 66, 34, 68, 7, "74LS90");
  board.chip(514, 66, 34, 78, 8, "74LS139");
  board.chip(196, 160, 84, 132, 12, version_b ? "2532 MPF-IB" : "2516 MPF-I");
  board.chip(302, 160, 84, 132, 12, "EPROM/RAM");
  board.chip(396, 160, 84, 132, 12, "6116 RAM");
  board.chip(514, 160, 34, 78, 8, "74LS139");
  board.chip(196, 402, 88, 158, 14, "Z80 CTC");
  board.chip(396, 334, 80, 228, 20, "8255");
  board.chip(324, 336, 34, 72, 7, "75491");
  board.chip(324, 486, 34, 72, 7, "75492");
  board.chip(514, 476, 34, 78, 7, "75491");
  board.shaded_box(212, 340, 60, 44, 8, {214, 214, 210}, {150, 150, 148});
  board.text("3.58", {242, 362}, 13, {60, 60, 60});
  board.text("U6", {204, 150}, 9, kPrint);
  board.text("U7", {310, 150}, 9, kPrint);
  board.text("U8", {404, 150}, 9, kPrint);
  board.text(version_b ? "MPF-IB" : "MPF-I", {238, 318}, 17, kPrint);
  board.disc({292, 88}, 9, {222, 170, 60});
  board.disc({392, 112}, 7, {222, 170, 60});
  board.capacitor({300, 470}, 13);
  board.capacitor({500, 340}, 13);
  for (int part = 0; part < 4; ++part) {
    board.resistor(158, 420 + part * 40, 30);
    board.resistor(290, 440 + part * 26, 28);
  }
  // the breadboard, the sockets and the regulator above it
  board.box(566, 158, 160, 396, 6, {238, 236, 226});
  for (int row = 0; row < 30; ++row) {
    for (int column = 0; column < 10; ++column) {
      board.box(584 + column * 12 + (column > 4 ? 10 : 0), 172 + row * 12.6, 3.4, 3.4, 0, {90, 90, 86});
    }
  }
  board.shaded_box(562, 40, 50, 44, 4, {44, 44, 46}, {20, 20, 22});
  board.shaded_box(620, 40, 50, 44, 4, {44, 44, 46}, {20, 20, 22});
  board.disc({587, 62}, 10, {8, 8, 8});
  board.disc({645, 62}, 10, {8, 8, 8});
  board.text("EAR", {587, 34}, 8, kPrint);
  board.text("MIC", {645, 34}, 8, kPrint);
  board.shaded_box(682, 40, 46, 68, 4, {44, 44, 46}, {20, 20, 22});
  board.shaded_box(566, 100, 104, 46, 3, {186, 188, 190}, {120, 122, 124});
  board.text("7805", {618, 123}, 13, {50, 50, 52});

  // the digits, four for the address and two for the data
  board.shaded_box(32, 574, 368, 92, 4, {60, 8, 10}, {38, 4, 6});
  constexpr std::array<double, kDigits> kDigitX{66, 124, 182, 240, 314, 372};
  for (const double x : kDigitX) {
    board.box(x - 26, 580, 52, 80, 2, {30, 4, 6});
    BoardPanel::Digit shape;
    shape.centre = {x - 2, 620};
    shape.height = 54;
    shape.colour = {255, 44, 30};
    panel.add_digit(shape);
  }
  board.text("MULTITECH", {214, 680}, 13, kPrint);
  panel.add_lamp({{444, 604}, 7, {60, 255, 70}});
  panel.add_lamp({{444, 646}, 7, {255, 40, 28}});
  board.text("TONE", {444, 622}, 9, kPrint);
  board.text("HALT", {444, 664}, 9, kPrint);
  for (int part = 0; part < 3; ++part) {
    board.resistor(472, 606 + part * 16, 40);
    board.resistor(668, 584 + part * 16, 40);
  }
  board.disc({590, 622}, 38, {30, 30, 32}); // the loudspeaker
  board.disc({590, 622}, 30, {62, 62, 64});
  board.disc({590, 622}, 9, {24, 24, 26});

  // the keypad on its black plate
  board.shaded_box(28, 694, kBoardWidth - 56, 316, 4, {34, 34, 36}, {18, 18, 20});
  boards::PadLook look;
  look.left = 44;
  look.top = 712;
  look.pitch_x = 76.5;
  look.pitch_y = 74;
  look.width = 66;
  look.height = 56;
  look.plain = {{244, 244, 238}, {20, 20, 22}};
  look.modifier = {{178, 184, 188}, {20, 20, 22}};
  look.accent = {{232, 96, 40}, {255, 250, 244}};
  add_pad(panel, keyboard_rows(version_b), look);

  if (printer) { // the paper, coming towards you
    board.box(kBoardWidth, 0, kPaperWidth, kPictureHeight, 0, {58, 52, 46});
    BoardPanel::Raster paper;
    paper.x = kBoardWidth + 24;
    paper.y = 20;
    paper.columns = MtpPrinter::kColumns;
    paper.rows = MtpPrinter::kPaperRows;
    paper.scale_x = 3;
    paper.scale_y = 2;
    paper.ink = {44, 48, 110};
    board.box(kBoardWidth + 6, 0, kPaperWidth - 12, 1024, 0, paper.paper);
    panel.add_raster(paper);
  }
}

// ---- the machine ----

bool is_version_b(const SettingsValues& settings) { return settings.get_string("model") == "mpf1b"; }

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Micro-Professor's tapes are WAV or CSW recordings.");
}

std::vector<std::uint8_t> read_rom(const CoreCreateParams& params, const char* id, std::size_t size, const char* what) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error(std::string("The Micro-Professor needs its ") + what + " (" + id +
                             "): see the firmware manager.");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Mpf1;

struct Link {
  Mpf1* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};

class Mpf1 final : public BoardMachine, private Printer {
  using Cpu = devices::Z80<Link>;
  friend Link;

  struct Ports {
    Mpf1& machine_;
    int ppi_port_a_input() { return machine_.read_keys(); }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return 0xFF; }
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*value*/, bool /*lower*/, bool /*upper*/) {}
  };

public:
  explicit Mpf1(const CoreCreateParams& params)
      : BoardMachine({is_version_b(params.sync_settings) ? "MPF-IB" : "MPF-I", "mpf1", kClockHz, kFrameCycles, kDigits,
                      static_cast<int>(kDigits) + 1,
                      kBoardWidth + (params.sync_settings.get_bool("printer") ? kPaperWidth : 0), kPictureHeight, kCase,
                      kMonitorFrames},
                     keyboard_rows(is_version_b(params.sync_settings)), {"hex", "txt", "bin"}, read_program),
        link_{this}, cpu_(link_), ports_{*this}, ppi_(ports_), cassette_({}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        reset_key_(keyboard_.key_index("Key RS")), monitor_key_(keyboard_.key_index("Key MONI")),
        interrupt_key_(keyboard_.key_index("Key INTR")), user_key_(keyboard_.key_index("Key USER")) {
    const SettingsValues& sync = params.sync_settings;
    const bool version_b = is_version_b(sync);
    const auto monitor = version_b ? read_rom(params, "mpf1.monitor_b", kMonitorSize, "monitor and BASIC")
                                   : read_rom(params, "mpf1.monitor", kMonitorSize / 2, "monitor");
    for (std::size_t at = 0; at < kMonitorSize; ++at) {
      rom_[at] = monitor[at % monitor.size()];
    }
    const std::string socket = sync.get_string("socket");
    if (socket == "basic") {
      const auto basic = read_rom(params, "mpf1.basic", kMonitorSize / 2, "BASIC");
      for (std::size_t at = 0; at < kBoardRomSize; ++at) {
        rom_[kSocket + at] = basic[at % basic.size()];
      }
    }
    more_ram_ = socket == "ram";
    if (sync.get_bool("speech")) {
      add_rom(read_rom(params, "mpf1.speech", kBoardRomSize, "speech board's ROM"), kSpeechRom);
      speech_.emplace(std::vector<std::uint8_t>{}, kSpeechHz, kClockHz, devices::Tms5220::Variant::kTms5200);
    }
    if (sync.get_bool("printer")) {
      add_rom(read_rom(params, "mpf1.printer", kBoardRomSize, "printer's ROM"), kPrinterRom);
      printer_.emplace(kClockHz);
    }
    if (sync.get_bool("sound_board")) {
      add_rom(read_rom(params, "mpf1.sound", kBoardRomSize, "sound board's ROM"), kSoundRom);
      psg_.emplace();
      psg_->set_variant(devices::Ay3891x::Variant::AY_3_8910);
      psg_->init_variable(kClockHz, kClockHz);
      psg_->set_pan(devices::Ay3891x::Pan::Mono);
    }

    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_, version_b, printer_.has_value());
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    if (printer_) {
      offer<Printer>(*this);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    cassette_.sample(input);
    if (printer_) {
      printer_->begin_frame();
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    monitor_held_ = keyboard_.pressed(monitor_key_);
    interrupt_held_ = keyboard_.pressed(interrupt_key_);
    if (monitor_held_) {
      break_ = true;
    }
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ >= ctc_.next_event()) {
        ctc_.run_to(clock_);
      }
      if (speech_busy_) {
        wait_for_speech();
      } else if (!stopped) {
        cpu_.FlagI = interrupt_request();
        cpu_.SetNonMaskableInterrupt(break_ || monitor_held_);
        cpu_.ExecuteOne();
      }
      if (printer_) {
        printer_->tick();
      }
      advance_clock(1);
    }
    if (speech_) {
      speech_->end_frame(frame_cycles_, synth_);
    }
    if (psg_) {
      psg_->end_frame(synth_, frame_cycles_);
    }
    tone_lamp_.end_frame(clock_, frame_cycles_);
    std::array<std::uint8_t, 2> lamps{};
    lamps[kToneLamp] = tone_lamp_.level(0, 0);
    lamps[kHaltLamp] = cpu_.halted ? 255 : 0;
    return end_board_frame(flags, lamps);
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    speaker_.set_volume(volume);
    if (psg_) {
      psg_->set_volume(volume);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("mpf1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("more_ram", std::span(socket_ram_));
      cpu_.sync_state(archive);
      archive.section("ppi", 1, [&] { ppi_.sync_state(archive); });
      archive.section("pio", 1, [&] { pio_.sync_state(archive); });
      archive.section("ctc", 1, [&] { ctc_.sync_state(archive); });
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      tone_lamp_.sync_state(archive, "tone_lamp");
      if (speech_) {
        archive.section("speech", 1, [&] { speech_->sync_fields(archive); });
      }
      if (psg_) {
        psg_->sync_state(archive);
      }
      if (printer_) {
        printer_->sync_state(archive);
      }
      archive.sync("speech_busy", speech_busy_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      archive.sync("fetches", fetches_);
      archive.sync("break", break_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  static constexpr int kMonitorFrames = 90;
  static constexpr int kStepFetches = 5; // from PC6's falling to the NMI

  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return program_or_bytes(image, kRam);
  }
  void add_rom(const std::vector<std::uint8_t>& rom, std::uint16_t address) {
    std::copy(rom.begin(), rom.end(), rom_.begin() + address);
  }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] int dot_width() const override { return MtpPrinter::kColumns; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return printer_->printed(); }

  void draw_rasters(BoardPanel& panel) override {
    if (printer_) {
      panel.draw_raster(0, printer_->paper());
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    socket_ram_.fill(0);
    monitor_held_ = false;
    interrupt_held_ = false;
    cpu_.SetNonMaskableInterrupt(false);
    if (speech_) {
      speech_->reset();
    }
    if (printer_) {
      printer_->clear();
    }
    restart_board();
    reset_line();
  }
  void reset_line() override {
    ppi_.reset();
    pio_.reset();
    ctc_.reset();
    cpu_.ResetLine();
    cpu_.FlagI = false;
    if (psg_) {
      psg_->update(synth_, static_cast<int>(sound_time()));
      psg_->reset();
    }
    if (printer_) {
      printer_->write(0);
    }
    speech_busy_ = false;
    update_outputs();
  }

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
  [[nodiscard]] std::uint8_t* ram_at(std::uint16_t address) {
    if (address >= kRam && address < kRam + kRamSize) {
      return &ram_[address - kRam];
    }
    return more_ram_ && address >= kSocket && address < kSocket + kRamSize ? &socket_ram_[address - kSocket] : nullptr;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    const std::uint8_t* byte = ram_at(address);
    return byte != nullptr ? *byte : rom_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (std::uint8_t* byte = ram_at(address); byte != nullptr) {
      *byte = value;
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 6) {
    case 0:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 1:
      return ctc_.read(port & 3, clock_);
    case 2:
      return pio_.read(port & 3);
    default:
      break;
    }
    if (port == 0xC1 && psg_) {
      psg_->update(synth_, static_cast<int>(sound_time()));
      return static_cast<std::uint8_t>(psg_->read());
    }
    if (port == 0xCB && printer_) {
      return printer_->read();
    }
    return port == 0xFE && speech_ ? read_speech() : 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 6) {
    case 0:
      ppi_.write(port & 3, value);
      update_outputs();
      return;
    case 1:
      ctc_.write(port & 3, value, clock_);
      return;
    case 2:
      pio_.write(port & 3, value);
      return;
    default:
      break;
    }
    if (psg_ && port == 0xC3) {
      psg_->select_register(value & 0x0F);
    } else if (psg_ && port == 0xC2) {
      psg_->update(synth_, static_cast<int>(sound_time()));
      psg_->write(value);
    } else if (printer_ && port == 0xCA) {
      printer_->write(value);
    } else if (speech_ && port == 0xFE) {
      auto& chip = speech_->at(static_cast<int>(sound_time()), synth_);
      chip.set_lines(kSpeechWrite);
      chip.data_w(value);
      speech_busy_ = true;
    }
  }

  // Port C's pins: high until the monitor has made it an output.
  [[nodiscard]] unsigned port_c() const {
    return static_cast<unsigned>((ppi_.port_c_latch() & 0xFF) | (ppi_.dir_cl_input() ? 0x0F : 0) |
                                 (ppi_.dir_cu_input() ? 0xF0 : 0));
  }
  int read_keys() {
    polled_ = true;
    unsigned rows = 0;
    for (std::size_t column = 0; column < kDigits; ++column) {
      if (((port_c() >> column) & 1) == 0) {
        rows |= keyboard_.line(column);
      }
    }
    if (keyboard_.pressed(user_key_)) {
      rows |= kUserKey;
    }
    const bool tape = cassette_.playing() && cassette_.ear();
    return static_cast<int>((~rows & 0x7F) | (tape ? kTapeIn : 0));
  }
  void update_outputs() {
    // Segments a to g and the point, as port B has them: e, g, f, a, b, c, point, d.
    constexpr std::array<std::uint8_t, 8> kSegmentOf{4, 6, 5, 0, 1, 2, 7, 3};
    const unsigned lines = ppi_.dir_b_input() ? 0 : ppi_.port_b_latch();
    std::uint32_t segments = 0;
    for (std::size_t line = 0; line < kSegmentOf.size(); ++line) {
      segments |= ((lines >> line) & 1) != 0 ? 1u << kSegmentOf[line] : 0u;
    }
    const unsigned selected = port_c();
    std::uint32_t digits = 0;
    for (std::size_t column = 0; column < kDigits; ++column) {
      digits |= ((selected >> column) & 1u) << (kDigits - 1 - column);
    }
    digits_.show(clock_, digits, segments);
    const bool tone = (selected & kToneOut) != 0;
    speaker_.set_level(synth_, sound_time(), tone);
    tone_lamp_.show(clock_, 1, tone ? 0 : 1);
    cassette_.output(tone);
    if ((selected & kNoBreak) != 0) {
      fetches_ = 0;
      break_ = false;
    }
  }
  void count_fetch() {
    if ((port_c() & kNoBreak) == 0 && !break_ && ++fetches_ == kStepFetches) {
      break_ = true;
    }
  }

  // ---- the speech board: the chip holds WAIT until it has taken or given the byte ----
  static constexpr std::uint8_t kSpeechWrite = 0x02; // /WS low
  static constexpr std::uint8_t kSpeechRead = 0x01;  // /RS low
  static constexpr std::uint8_t kSpeechIdle = 0x03;

  std::uint8_t read_speech() {
    auto& chip = speech_->at(static_cast<int>(sound_time()), synth_);
    chip.set_lines(kSpeechRead);
    while (chip.io_pending()) { // about 20 microseconds
      chip.io_clock();
    }
    const std::uint8_t status = chip.status_r();
    chip.set_lines(kSpeechIdle);
    return status;
  }
  void wait_for_speech() {
    auto& chip = speech_->at(static_cast<int>(sound_time()), synth_);
    if (!chip.ready_low()) {
      chip.set_lines(kSpeechIdle);
      speech_busy_ = false;
    }
  }

  // ---- interrupts: the key, or the CTC and after it the PIO ----
  [[nodiscard]] bool interrupt_request() const {
    return interrupt_held_ || ctc_.interrupt_request() || (ctc_.ieo(true) && pio_.interrupt_request());
  }
  void acknowledge_interrupt() {
    if (ctc_.interrupt_request()) {
      vector_ = ctc_.acknowledge();
    } else {
      vector_ = ctc_.ieo(true) && pio_.interrupt_request() ? pio_.acknowledge() : 0xFF;
    }
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else {
      pio_.reti();
    }
  }

  std::array<std::uint8_t, 0x10000> rom_ = [] {
    std::array<std::uint8_t, 0x10000> empty{};
    empty.fill(0xFF);
    return empty;
  }();
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kRamSize> socket_ram_{};
  bool more_ram_ = false;

  Link link_;
  Cpu cpu_;
  Ports ports_;
  devices::Ppi8255<Ports> ppi_;
  devices::Z80Pio pio_;
  devices::Z80Ctc ctc_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  boards::LightMeter tone_lamp_{1, 1};
  std::optional<devices::Tms5220Clocked> speech_;
  std::optional<devices::Ay3891x> psg_;
  std::optional<MtpPrinter> printer_;
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_).first(kMonitorSize), false};

  const std::size_t reset_key_;
  const std::size_t monitor_key_;
  const std::size_t interrupt_key_;
  const std::size_t user_key_;
  bool monitor_held_ = false; // from the frame's input, not state
  bool interrupt_held_ = false;
  bool speech_busy_ = false; // the processor waits
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0xFF;
  int fetches_ = 0; // U4, a 74LS90
  bool break_ = false;
  bool reset_key_held_ = false;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->peek(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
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
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Mpf1Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "");
    const auto add = [&list](const char* id, const char* name, const char* about, const char* option) {
      list.push_back({id, name, about, {{"model", std::string("mpf1b")}, {option, SettingValue(true)}}});
    };
    add("mpf1b-printer", "MPF-IB with printer", "With the PRT-MPF, which lists programs and disassembles the Z80.",
        "printer");
    add("mpf1b-speech", "MPF-IB with speech", "With the SSB-MPF and its talking clock.", "speech");
    add("mpf1b-sound", "MPF-IB with sound", "With the SGB-MPF, an AY-3-8910 played from the keys.", "sound_board");
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mpf1",
                                "",
                                "Micro-Professor MPF-I",
                                "MPF-I",
                                "Vitrine contributors",
                                "A Z80 board in a book, to learn machine code on, from the company that became Acer.",
                                "Multitech",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 1.79 MHz", "six 7-segment digits, red",
         "one-bit loudspeaker; AY-3-8910 and TMS5200 on add-on boards", "2K or 4K", "cassette, Z80 PIO, Z80 CTC"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "mpf1b", {{"mpf1", "MPF-I"}, {"mpf1b", "MPF-IB"}});
      schema.add_enum("socket", "Socket U7",
                      "What is at 2000: nothing, the BASIC that was sold for the MPF-I (the MPF-IB has it already), or "
                      "2K more of memory.",
                      "empty", {{"empty", "Empty"}, {"basic", "BASIC-MPF"}, {"ram", "2K of memory"}});
      schema.add_bool(
          "printer", "Printer board (PRT-MPF)",
          "A thermal printer for 20 characters. ADDR 6000 GO disassembles, 6300 prints memory, 6400 lists a "
          "BASIC program.",
          false);
      schema.add_bool("speech", "Speech board (SSB-MPF)", "A TMS5200. ADDR 5000 GO is a talking clock.", false);
      schema.add_bool("sound_board", "Sound board (SGB-MPF)", "An AY-3-8910. ADDR C000 GO plays it from the keys.",
                      false);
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
        {"mpf1.monitor", "MPF-I monitor", false, {{"f618e2044b8f6e055e4d9a4c719b53bf16e22330", 0x800, "mpf1.u6"}}},
        {"mpf1.monitor_b",
         "MPF-IB monitor and BASIC",
         true,
         {{"99cfbab739d71a914c39302d384d77bddc4b705b", 0x1000, "mpf1b.u6"}}},
        {"mpf1.basic", "BASIC-MPF", false, {{"36271201266ee7f6435c46cf41bc2ef9f77505b6", 0x800, "basic-mpf.bin"}}},
        {"mpf1.printer", "PRT-MPF", false, {{"f31536ee9dbb9babb9ce16a7490db654ca0b5749", 0x1000, "prt-ib.u5"}}},
        {"mpf1.speech", "SSB-MPF", false, {{"35847f8164eed4c0794a8b74e5d7fa972b10eb90", 0x1000, "ssb-mpf.bin"}}},
        {"mpf1.sound", "SGB-MPF", false, {{"13f3c7243d691b66ad5f0dcbbc16488c8905a394", 0x1000, "sgb-mpf.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows(true));
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Mpf1>(params); }
};

} // namespace

const emu::CoreFactory& mpf1_factory() {
  static const Mpf1Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
