// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ddr/lc80.cpp (BSD-3-Clause, Curt Coder, hap), for the ports' and the keys' wiring
// Modifications: written anew as a machine of Vitrine's

// The Lerncomputer LC 80 (1984) of VEB Mikroelektronik "Karl Marx" Erfurt: a U880 (the GDR's Z80) at 900 kHz in a
// folder like a book's, with a pocket calculator's keypad for its keys.
//
//   0000-03FF, 0800-0BFF  the monitor in two U505s; later boards have one 2716 at 0000
//   2000-23FF  RAM, on the board up to 2FFF
//
//   F4-F7  the first PIO: port A the segments, active low; port B bit 0 the tape input, bit 1 the tape output, the
//          loudspeaker and the OUT light, bits 2 to 7 the digits, active low, which are the keys' columns too
//   F8-FB  the second PIO: port B bits 4 to 7 the keys' rows; the rest is the user's
//   EC-EF  the CTC
//
// Two others are here: the "LC 80.2", its monitor written anew by Eckart Buschendorf in 1991, and the board with the
// chess program, faster and with 12K of ROM, which only a few were made of.
//
// See docs/lc80.md.

#include "cores/boards/lc80.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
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
using boards::Point;

constexpr int kFramesASecond = 50;
constexpr int kClockHz = 900'000;
constexpr int kChessClockHz = 1'650'000; // a 3.3 MHz crystal, halved

constexpr std::uint16_t kRam = 0x2000;
constexpr std::size_t kMostRam = 0x1000;

// The monitor's variables.
constexpr std::uint16_t kAddress = 0x23F8; // the one on the display, where EX starts

constexpr std::size_t kDigits = 6;
constexpr std::uint8_t kTapeIn = 0x01;
constexpr std::uint8_t kSoundOut = 0x02;

// ---- the keys ----

// A key's column is numbered as the digit that is lit with it, 0 at the right.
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

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key RES", "RES", -1, 0, "Backspace", kAccent), key("Key ADR", "ADR", 5, 3, "Left, Keypad *", kModifier),
        key("Key DAT", "DAT", 5, 2, "Right, Keypad .", kModifier),
        key("Key +", "+", 2, 1, "Up, Space, Keypad Plus", kModifier),
        key("Key -", "-", 5, 0, "Down, -, Keypad -", kModifier)},
       0.0f},
      {{key("Key NMI", "NMI", -1, 0, "N", kAccent), key("Key C", "C", 4, 3, "C"), key("Key D", "D", 4, 2, "D"),
        key("Key E", "E", 3, 1, "E"), key("Key F", "F", 4, 0, "F")},
       0.0f},
      {{key("Key ST", "ST", 0, 2, "S", kModifier), key("Key 8", "8", 3, 3, "8, Keypad 8"),
        key("Key 9", "9", 3, 2, "9, Keypad 9"), key("Key A", "A", 4, 1, "A"), key("Key B", "B", 3, 0, "B")},
       0.0f},
      {{key("Key LD", "LD", 0, 1, "L", kModifier), key("Key 4", "4", 2, 3, "4, Keypad 4"),
        key("Key 5", "5", 2, 2, "5, Keypad 5"), key("Key 6", "6", 5, 1, "6, Keypad 6"),
        key("Key 7", "7", 2, 0, "7, Keypad 7")},
       0.0f},
      {{key("Key EX", "EX", 0, 3, "Return, Keypad Enter", kModifier), key("Key 0", "0", 1, 3, "0, Keypad 0"),
        key("Key 1", "1", 1, 2, "1, Keypad 1"), key("Key 2", "2", 1, 1, "2, Keypad 2"),
        key("Key 3", "3", 1, 0, "3, Keypad 3")},
       0.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 900;
constexpr int kPictureHeight = 1000;
constexpr Colour kBoardBrown{112, 80, 46};
constexpr Colour kTrack{198, 190, 172};
constexpr Colour kLeather{120, 60, 36};
constexpr Colour kPrint{236, 232, 222};

constexpr std::size_t kOutLamp = 0;
constexpr std::size_t kHaltLamp = 1;

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.box(0, 0, kPictureWidth, kPictureHeight, 0, kLeather); // the folder it lies in
  board.box(26, 26, kPictureWidth - 52, kPictureHeight - 52, 3, kBoardBrown);
  for (int track = 0; track < 7; ++track) {
    const double y = 470 + track * 11;
    const double bend = 150 + track * 9;
    board.line({54, y}, {bend, y}, 3, kTrack);
    board.line({bend, y}, {bend + 30, y + 60}, 3, kTrack);
    board.line({bend + 30, y + 60}, {470, y + 60}, 3, kTrack);
    const double lower = 690 + track * 11;
    const double turn = 240 + track * 12;
    board.line({54, lower}, {turn, lower}, 3, kTrack);
    board.line({turn, lower}, {turn + 60, 820}, 3, kTrack);
  }
  for (const Point corner :
       {Point{46, 46}, Point{854, 46}, Point{46, 400}, Point{854, 400}, Point{46, 954}, Point{854, 954}}) {
    board.disc(corner, 11, {190, 190, 186});
    board.line({corner.x - 7, corner.y}, {corner.x + 7, corner.y}, 3, {70, 70, 70});
  }
  // the regulator between its cooling fins, and the big capacitor
  for (int fin = 0; fin < 7; ++fin) {
    if (fin != 3) {
      board.shaded_box(70, 40 + fin * 27, 120, 15, 2, {40, 40, 42}, {14, 14, 16});
    }
  }
  board.box(74, 118, 112, 34, 14, {168, 166, 160});
  board.disc({130, 135}, 15, {202, 200, 194});
  board.shaded_box(222, 74, 44, 118, 12, {60, 176, 176}, {24, 102, 106});
  // the tape's socket, the loudspeaker
  board.disc({306, 78}, 22, {38, 38, 40});
  board.disc({450, 74}, 26, {34, 34, 36});
  board.disc({450, 74}, 14, {150, 150, 146});
  board.box(560, 44, 160, 134, 8, {180, 180, 174});
  board.disc({640, 111}, 54, {206, 206, 200});
  for (int hole = 0; hole < 8; ++hole) {
    constexpr std::array<Point, 8> kHoles{
        {{26, 0}, {18, 18}, {0, 26}, {-18, 18}, {-26, 0}, {-18, -18}, {0, -26}, {18, -18}}};
    const Point offset = kHoles[static_cast<std::size_t>(hole)];
    board.disc({640 + offset.x, 111 + offset.y}, 5, {60, 60, 58});
  }
  board.disc({640, 111}, 7, {60, 60, 58});

  board.chip(60, 262, 250, 56, 20, "UD880D");
  board.chip(560, 200, 196, 48, 14, "UD857D CTC");
  board.chip(520, 272, 250, 56, 20, "UD855D PIO");
  board.chip(452, 868, 250, 56, 20, "UD855D PIO");
  board.chip(60, 372, 150, 48, 12, "U505 BM075");
  board.chip(60, 434, 150, 30, 12, "U505 BM076");
  board.chip(286, 384, 110, 34, 9, "U214D");
  board.chip(410, 384, 74, 34, 9, "U214D");
  board.chip(286, 440, 110, 34, 8, "DS8205");
  board.chip(410, 440, 74, 34, 7, "DL000");
  for (int chip = 0; chip < 2; ++chip) {
    board.chip(70 + chip * 130, 880, 104, 34, 9, "U214D");
  }
  for (int part = 0; part < 8; ++part) {
    board.resistor(330 + (part % 2) * 66, 548 + (part / 2) * 16, 52);
    board.resistor(180, 560 + part * 17, 52);
  }
  for (int can = 0; can < 6; ++can) { // the digits' transistors
    board.disc({350.0 + (can % 3) * 44, 742.0 + (can / 3) * 52}, 17, {150, 148, 142});
    board.disc({350.0 + (can % 3) * 44, 740.0 + (can / 3) * 52}, 12, {204, 202, 196});
  }
  board.box(802, 180, 34, 200, 3, {168, 170, 170}); // the connectors
  board.box(812, 520, 34, 330, 3, {168, 170, 170});
  for (int pin = 0; pin < 29; ++pin) {
    board.box(806, 528 + pin * 11, 8, 5, 1, {206, 178, 100});
  }

  // three pairs of green VQE 23s, and the two lights beside them
  for (int pair = 0; pair < 3; ++pair) {
    board.shaded_box(506 + pair * 92, 350, 90, 66, 3, {14, 30, 12}, {8, 20, 8});
  }
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {529 + static_cast<double>(digit) * 45.6, 383};
    shape.height = 42;
    shape.colour = {120, 255, 60};
    panel.add_digit(shape);
  }
  panel.add_lamp({{490, 360}, 8, {90, 255, 70}});
  panel.add_lamp({{490, 404}, 8, {255, 40, 28}});
  board.text("OUT", {462, 360}, 11, kPrint);
  board.text("HALT", {458, 404}, 11, kPrint);

  // the calculator's front that carries the keys
  board.shaded_box(500, 430, 296, 430, 16, {44, 44, 48}, {20, 20, 22});
  board.box(516, 512, 264, 332, 5, {210, 210, 204});
  board.box(540, 446, 216, 46, 4, {226, 226, 220});
  board.text("LC80", {648, 470}, 26, {30, 30, 32});
  const Colour ink{40, 40, 42};
  board.text("PIO  AD  BD  AC  BC", {648, 530}, 10, ink);
  board.text("ADR  F8  F9  FA  FB", {648, 546}, 10, ink);
  board.text("CTC   0   1   2   3", {648, 566}, 10, ink);
  board.text("ADR  EC  ED  EE  EF", {648, 582}, 10, ink);
  boards::PadLook look;
  look.left = 526;
  look.top = 604;
  look.pitch_x = 50;
  look.pitch_y = 48;
  look.width = 43;
  look.height = 36;
  look.plain = {{244, 242, 232}, {24, 24, 26}};
  look.modifier = {{42, 42, 46}, {244, 244, 240}};
  look.accent = {{206, 50, 44}, {250, 248, 244}};
  add_pad(panel, keyboard_rows(), look);
}

// ---- the machine ----

enum class Model { TwoRoms, OneRom, Version2, Chess };

Model model_of(const SettingsValues& settings) {
  const std::string model = settings.get_string("model");
  return model == "lc80a"    ? Model::OneRom
         : model == "lc80_2" ? Model::Version2
         : model == "lc80e"  ? Model::Chess
                             : Model::TwoRoms;
}
// The monitor tests the memory, then plays its tune and greets its user before it takes a key; version 2 is quick.
int monitor_frames(const SettingsValues& settings) { return model_of(settings) == Model::Version2 ? 160 : 750; }
int clock_of(const SettingsValues& settings) { return model_of(settings) == Model::Chess ? kChessClockHz : kClockHz; }

// A piece of a model's ROM.
struct RomPart {
  Model model;
  const char* firmware;
  std::uint16_t address;
  std::uint16_t size;
};
constexpr std::array kRomParts = {
    RomPart{Model::TwoRoms, "lc80.bm075", 0x0000, 0x400},     RomPart{Model::TwoRoms, "lc80.bm076", 0x0800, 0x400},
    RomPart{Model::OneRom, "lc80.2716", 0x0000, 0x800},       RomPart{Model::Version2, "lc80.version2", 0x0000, 0x1000},
    RomPart{Model::Chess, "lc80.chess_0000", 0x0000, 0x1000}, RomPart{Model::Chess, "lc80.chess_1000", 0x1000, 0x1000},
    RomPart{Model::Chess, "lc80.chess_c000", 0x4000, 0x1000},
};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The LC 80's tapes are WAV or CSW recordings.");
}

class Lc80;

struct Link {
  Lc80* machine_;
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

class Lc80 final : public BoardMachine {
  using Cpu = devices::Z80<Link>;
  friend Link;

public:
  explicit Lc80(const CoreCreateParams& params)
      : BoardMachine({"LC 80", "lc80", clock_of(params.sync_settings), clock_of(params.sync_settings) / kFramesASecond,
                      kDigits, static_cast<int>(kDigits) + 1, kPictureWidth, kPictureHeight, kBoardBrown,
                      monitor_frames(params.sync_settings)},
                     keyboard_rows(), {"hex", "txt", "bin"}, read_program),
        decoded_(model_of(params.sync_settings) == Model::Chess ? 0x7FFF : 0x3FFF),
        ram_size_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024), link_{this},
        cpu_(link_), cassette_({}, read_cassette, clock_, clock_of(params.sync_settings)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_).first(ram_size_)), reset_key_(keyboard_.key_index("Key RES")),
        interrupt_key_(keyboard_.key_index("Key NMI")) {
    rom_.fill(0xFF);
    for (const RomPart& part : kRomParts) {
      if (part.model == model_of(params.sync_settings)) {
        load_rom(params, part);
      }
    }
    pio_.in_pb = [this] { return static_cast<std::uint8_t>(~kTapeIn | (tape_level() ? 0 : kTapeIn)); };
    pio_.out_pa = [this](std::uint8_t lines) {
      segment_lines_ = lines;
      update_outputs();
    };
    pio_.out_pb = [this](std::uint8_t lines) {
      digit_lines_ = lines;
      update_outputs();
    };
    key_pio_.in_pb = [this] { return read_keys(); };

    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    cassette_.sample(input);
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    cpu_.SetNonMaskableInterrupt(keyboard_.pressed(interrupt_key_));
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      if (clock_ >= ctc_.next_event()) {
        ctc_.run_to(clock_);
      }
      if (!stopped) {
        cpu_.FlagI = interrupt_request();
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    out_lamp_.end_frame(clock_, frame_cycles_);
    std::array<std::uint8_t, 2> lamps{};
    lamps[kOutLamp] = out_lamp_.level(0, 0);
    lamps[kHaltLamp] = cpu_.halted ? 255 : 0;
    return end_board_frame(flags, lamps);
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("lc80", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      archive.section("pio", 1, [&] { pio_.sync_state(archive); });
      archive.section("key_pio", 1, [&] { key_pio_.sync_state(archive); });
      archive.section("ctc", 1, [&] { ctc_.sync_state(archive); });
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      out_lamp_.sync_state(archive, "out_lamp");
      archive.sync("segment_lines", segment_lines_);
      archive.sync("digit_lines", digit_lines_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("vector", vector_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return program_or_bytes(image, kRam);
  }

  void load_rom(const CoreCreateParams& params, const RomPart& part) {
    const auto rom = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!rom || rom->size() != part.size) {
      throw std::runtime_error(std::string("The LC 80 needs its monitor (") + part.firmware +
                               "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin() + part.address);
    if (part.model == Model::TwoRoms) { // A10 isn't connected to them: each is there twice
      std::copy(rom->begin(), rom->end(), rom_.begin() + part.address + part.size);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cpu_.SetNonMaskableInterrupt(false);
    restart_board();
    reset_line();
  }
  void reset_line() override {
    pio_.reset();
    key_pio_.reset();
    ctc_.reset();
    cpu_.ResetLine();
    cpu_.FlagI = false;
    segment_lines_ = 0xFF; // the ports are inputs until the monitor sets them up, and the lines go high
    digit_lines_ = 0xFF;
    update_outputs();
  }

  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    poke(kAddress, static_cast<std::uint8_t>(start & 0xFF));
    poke(kAddress + 1, static_cast<std::uint8_t>(start >> 8));
  }

  // ---- memory ----
  [[nodiscard]] bool in_ram(std::uint16_t address) const {
    const std::uint16_t decoded = address & decoded_ & 0xEFFF; // A12 isn't decoded there
    return decoded >= kRam && decoded < kRam + ram_size_;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return in_ram(address) ? ram_[address & (kMostRam - 1)] : rom_[address & decoded_];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (in_ram(address)) {
      ram_[address & (kMostRam - 1)] = value;
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint16_t port) {
    switch (port & 0x1C) {
    case 0x0C:
      return ctc_.read(port & 3, clock_);
    case 0x14:
      return pio_.read(port & 3);
    case 0x18:
      return key_pio_.read(port & 3);
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port & 0x1C) {
    case 0x0C:
      ctc_.write(port & 3, value, clock_);
      break;
    case 0x14:
      pio_.write(port & 3, value);
      break;
    case 0x18:
      key_pio_.write(port & 3, value);
      break;
    default:
      break;
    }
  }
  bool tape_level() { return cassette_.playing() && cassette_.ear(); }

  // The columns that are chosen, a set bit for each: bits 2 to 7 of the first PIO's port B, active low.
  [[nodiscard]] unsigned columns() const { return (~unsigned{digit_lines_} >> 2) & 0x3F; }

  std::uint8_t read_keys() {
    polled_ = true;
    unsigned rows = 0;
    for (std::size_t column = 0; column < kDigits; ++column) {
      if (((columns() >> column) & 1) != 0) {
        rows |= keyboard_.line(column);
      }
    }
    return static_cast<std::uint8_t>(~(rows << 4));
  }
  void update_outputs() {
    // Segments a to g and the point, as port A has them: b, f, a, g, point, c, e, d.
    constexpr std::array<std::uint8_t, 8> kSegmentOf{1, 5, 0, 6, 7, 2, 4, 3};
    std::uint32_t segments = 0;
    for (std::size_t line = 0; line < kSegmentOf.size(); ++line) {
      segments |= ((segment_lines_ >> line) & 1) == 0 ? 1u << kSegmentOf[line] : 0u;
    }
    std::uint32_t digits = 0;
    for (std::size_t column = 0; column < kDigits; ++column) {
      digits |= ((columns() >> column) & 1u) << (kDigits - 1 - column);
    }
    digits_.show(clock_, digits, segments);
    const bool out = (digit_lines_ & kSoundOut) != 0;
    speaker_.set_level(synth_, sound_time(), !out);
    out_lamp_.show(clock_, 1, out ? 0 : 1);
    cassette_.output(out);
  }

  // ---- interrupts: the CTC comes first in the chain, then the user's PIO, then the other ----
  [[nodiscard]] bool interrupt_request() const {
    if (ctc_.interrupt_request()) {
      return true;
    }
    if (!ctc_.ieo(true)) {
      return false;
    }
    return key_pio_.interrupt_request() || (key_pio_.ieo(true) && pio_.interrupt_request());
  }
  void acknowledge_interrupt() {
    if (ctc_.interrupt_request()) {
      vector_ = ctc_.acknowledge();
    } else if (key_pio_.interrupt_request()) {
      vector_ = key_pio_.acknowledge();
    } else {
      vector_ = pio_.interrupt_request() ? pio_.acknowledge() : 0xFF;
    }
  }
  void return_from_interrupt() {
    if (!ctc_.ieo(true)) {
      ctc_.reti();
    } else if (!key_pio_.ieo(true)) {
      key_pio_.reti();
    } else {
      pio_.reti();
    }
  }

  const std::uint16_t decoded_;
  const std::size_t ram_size_;
  std::array<std::uint8_t, 0x8000> rom_{};
  std::array<std::uint8_t, kMostRam> ram_{};

  Link link_;
  Cpu cpu_;
  devices::Z80Pio pio_;
  devices::Z80Pio key_pio_;
  devices::Z80Ctc ctc_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  boards::LightMeter out_lamp_{1, 1};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};

  const std::size_t reset_key_;
  const std::size_t interrupt_key_;
  std::uint8_t segment_lines_ = 0xFF; // the first PIO's ports
  std::uint8_t digit_lines_ = 0xFF;
  std::uint8_t last_fetch_ = 0;
  std::uint8_t vector_ = 0xFF;
  bool reset_key_held_ = false;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->peek(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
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
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Lc80Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "");
    for (MachinePreset& preset : list) { // the ones that need all four memory chips
      const auto model = preset.values.find("model");
      if (model != preset.values.end() &&
          (std::get<std::string>(model->second) == "lc80_2" || std::get<std::string>(model->second) == "lc80e")) {
        preset.values["ram"] = std::string("4");
      }
    }
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"lc80",
                                "",
                                "LC 80",
                                "LC 80",
                                "Vitrine contributors",
                                "An East German Z80 trainer for learning to program, in a case that opens like a book.",
                                "VEB Mikroelektronik Erfurt",
                                1984};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"lc80|lc80a", "Zilog Z80 (U880), 900 kHz", "six 7-segment digits, green", "one-bit loudspeaker", "1K to 4K",
         "cassette, two Z80 PIOs, Z80 CTC"},
        {"lc80_2", "Zilog Z80 (U880), 900 kHz", "six 7-segment digits, green", "one-bit loudspeaker", "4K",
         "cassette, two Z80 PIOs, Z80 CTC"},
        {"lc80e", "Zilog Z80 (U880), 1.65 MHz", "six 7-segment digits, green", "one-bit loudspeaker", "4K",
         "cassette, chess in ROM, two Z80 PIOs, Z80 CTC"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model", "", "lc80",
          {{"lc80", "LC 80"}, {"lc80a", "LC 80 (one ROM)"}, {"lc80_2", "LC 80.2"}, {"lc80e", "LC 80 with chess"}});
      schema.add_enum("ram", "Memory", "1K as sold; there are places on the board for 4K.", "1",
                      {{"1", "1K"}, {"2", "2K"}, {"4", "4K"}});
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
        {"lc80.bm075", "Monitor, 0000", true, {{"044440b13e62addbc3f6a77369cfd16f99b39752", 0x400, "BM075"}}},
        {"lc80.bm076", "Monitor, 0800", true, {{"3a6cbd0c57c38eadb7055dca4b396c348567d1d5", 0x400, "BM076"}}},
        {"lc80.2716", "Monitor in one ROM", false, {{"6fff953f0f1eee829fd774366313ab7e8053468c", 0x800, "2716"}}},
        {"lc80.version2", "LC 80.2 monitor", false, {{"d9cddaf847831e4ab21854c0f895348b7fda20b8", 0x1000, "LC 80.2"}}},
        {"lc80.chess_0000",
         "Chess board's monitor, 0000",
         false,
         {{"f2be3f2a9d3780d59657e49b3abeffb0fc13db89", 0x1000, "chess, 0000"}}},
        {"lc80.chess_1000",
         "Chess board's monitor, 1000",
         false,
         {{"0ea019b0944736ae5b842bf9aa3537300f259b98", 0x1000, "chess, 1000"}}},
        {"lc80.chess_c000",
         "Chess program, C000",
         false,
         {{"2f7b3fd046c965185606253f6cd9372da289ca6f", 0x1000, "chess, C000"}}},
    };
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::string(model == "lc80_2" || model == "lc80e" ? "4" : "1")}}; // four chips
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Lc80>(params); }
};

} // namespace

const emu::CoreFactory& lc80_factory() {
  static const Lc80Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
