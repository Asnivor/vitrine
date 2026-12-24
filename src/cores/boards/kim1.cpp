// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MOS Technology KIM-1 (1976; Commodore's from the end of that year): a 6502 at 1 MHz, 1K of RAM, two 6530s with
// the monitor in them, six digits, 23 keys and a cassette interface.
//
//   0000-03FF  RAM
//   0400-13FF  sockets of the address decoder for 4K more
//   1700-173F  the second 6530's ports and timer (the application connector's)
//   1740-177F  the first one's: keys, digits, teleprinter and tape
//   1780-17FF  their 64 bytes of RAM each: the monitor uses the last 25
//   1800-1BFF  the 6530-003's ROM: tape
//   1C00-1FFF  the 6530-002's ROM: keys and digits, with the vectors
//
// A13 to A15 aren't decoded, so all of it is there eight times: that is where the vectors at FFFA come from.
//
// Written from the KIM-1 User Manual and its schematic; MAME's src/mame/commodore/kim1.cpp (GPL-2.0-or-later, Juergen
// Buchmueller, Dirk Best and others) was read beside them. No code was taken. See docs/kim1.md.

#include "cores/boards/kim1.h"

#include "cores/boards/board_machine.h"
#include "cores/boards/kim_receiver.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/kim_tape/kim_tape.h"

#include <algorithm>
#include <array>
#include <bit>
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
using boards::Point;

constexpr int kClockHz = 1'000'000;
constexpr int kFrameCycles = kClockHz / 60; // there is no video: a frame is what a television's would be

constexpr std::size_t kRomSize = 0x400;
constexpr std::size_t kSmallRam = 0x80; // both 6530s'
constexpr std::uint16_t kDecoded = 0x1FFF;
constexpr std::uint16_t kSockets = 0x0400;    // where the decoder's empty places begin
constexpr std::uint16_t kSocketsEnd = 0x1400; // and end
constexpr std::uint16_t kExpansion = 0x2000;
constexpr std::uint16_t kExpansionEnd = 0xE000;
constexpr std::uint16_t kIo = 0x1700;
constexpr std::uint16_t kIoRam = 0x1780;
constexpr std::uint16_t kTapeRom = 0x1800;
constexpr std::uint16_t kKeyRom = 0x1C00;
constexpr std::uint16_t kFirst6530 = 0x40; // the address bit that chooses it

// The first 6530's port B.
constexpr std::uint8_t kTapeOutEnable = 0x20;
constexpr std::uint8_t kTape = 0x80;

// The monitor's variables.
constexpr std::uint16_t kPointer = 0x00FA;   // the address on the display, low byte first
constexpr std::uint16_t kNmiVector = 0x17FA; // where ST and the SST switch go
constexpr std::uint16_t kIrqVector = 0x17FE; // and BRK
constexpr std::uint16_t kMonitorEntry = 0x1C00;
constexpr std::uint16_t kUsualStart = 0x0200;

constexpr std::size_t kDigits = 6;

// ---- the keys ----

constexpr float kKeyWidth = 1.2f;

MatrixKey pad(const char* control, const char* label, int line, int bit, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey key;
  key.control = control;
  key.label = label;
  key.line = line;
  key.bit = bit;
  key.host = host;
  key.width = kKeyWidth;
  key.look = look;
  return key;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{pad("Key GO", "GO", 2, 1, "Enter, Keypad Enter", kAccent), pad("Key ST", "ST", -1, 0, "S", kModifier),
        pad("Key RS", "RS", -1, 0, "R", kModifier), pad("Switch SST", "SST", -1, 0, "T", kModifier)},
       0.0f},
      {{pad("Key AD", "AD", 2, 4, "Left", kModifier), pad("Key DA", "DA", 2, 3, "Right", kModifier),
        pad("Key PC", "PC", 2, 0, "P", kModifier), pad("Key +", "+", 2, 2, "Up, Space, Keypad Plus", kModifier)},
       0.0f},
      {{pad("Key C", "C", 1, 1, "C"), pad("Key D", "D", 1, 0, "D"), pad("Key E", "E", 2, 6, "E"),
        pad("Key F", "F", 2, 5, "F")},
       0.0f},
      {{pad("Key 8", "8", 1, 5, "8, Keypad 8"), pad("Key 9", "9", 1, 4, "9, Keypad 9"), pad("Key A", "A", 1, 3, "A"),
        pad("Key B", "B", 1, 2, "B")},
       0.0f},
      {{pad("Key 4", "4", 0, 2, "4, Keypad 4"), pad("Key 5", "5", 0, 1, "5, Keypad 5"),
        pad("Key 6", "6", 0, 0, "6, Keypad 6"), pad("Key 7", "7", 1, 6, "7, Keypad 7")},
       0.0f},
      {{pad("Key 0", "0", 0, 6, "0, Keypad 0"), pad("Key 1", "1", 0, 5, "1, Keypad 1"),
        pad("Key 2", "2", 0, 4, "2, Keypad 2"), pad("Key 3", "3", 0, 3, "3, Keypad 3")},
       0.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 780;
constexpr int kPictureHeight = 1000;
constexpr Colour kBoardGreen{24, 60, 30};
constexpr Colour kTrack{74, 118, 34};
constexpr Colour kPrint{214, 222, 210};
constexpr Colour kGold{206, 162, 66};

// Laid out as the board is: the two edge connectors down the left, the processor and the 6530s beside them, the eight
// memories in a column, the tape's circuits at the bottom, and the display over the keypad at the right.
void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.tracks({110, 60}, {380, 90}, 9, 11, kTrack);
  board.tracks({110, 250}, {470, 330}, 9, 11, kTrack);
  board.tracks({110, 440}, {740, 420}, 7, 11, kTrack);
  board.tracks({110, 540}, {420, 640}, 10, 11, kTrack);
  board.tracks({110, 900}, {470, 950}, 6, 11, kTrack);
  for (const double top : {46.0, 640.0}) {
    for (int finger = 0; finger < 22; ++finger) {
      const double y = top + finger * 14.3;
      board.box(0, y, 32, 8.5, 1, kGold);
      board.line({32, y + 4}, {112, y + 4 + (finger % 3) * 2}, 3, kTrack);
    }
  }
  board.box(0, 366, 34, 262, 0, {10, 12, 10}); // where the board is cut away between them
  for (const Point corner : {Point{62, 26}, {746, 26}, {62, 974}, {746, 974}}) {
    board.hole(corner, 11);
  }

  board.chip(136, 126, 192, 54, 20, "MCS6502");
  board.chip(136, 262, 192, 54, 20, "MCS6530-003");
  board.chip(136, 382, 192, 58, 20, "MCS6530-002");
  for (int chip = 0; chip < 8; ++chip) {
    board.chip(412, 32 + chip * 46, 74, 32, 8, "6102");
  }
  board.chip(526, 156, 30, 74, 7, "7404");
  board.chip(526, 246, 30, 74, 7, "7438");
  board.chip(572, 334, 30, 74, 8, "74145");
  board.chip(404, 560, 30, 74, 7, "7406");
  board.chip(166, 664, 28, 74, 7, "LM565");
  board.chip(254, 630, 28, 74, 7, "7438");
  board.chip(404, 712, 28, 74, 7, "7400");
  board.chip(166, 806, 28, 74, 4, "LM311");
  board.chip(306, 834, 28, 54, 4, "");
  board.shaded_box(544, 30, 66, 60, 6, {196, 200, 204}, {132, 136, 142}); // the crystal
  board.text("1.0 MHZ", {577, 60}, 8, {60, 62, 66});
  board.box(606, 126, 138, 38, 2, {208, 212, 206});
  board.text("KIM-1", {675, 145}, 26, {28, 60, 34});
  board.text("MOS TECHNOLOGY", {675, 186}, 10, kPrint);
  // capacitors: the long yellow ones lying about the tape's circuits
  constexpr Colour kYellow{216, 200, 120};
  for (const Point place : {Point{360, 196}, {558, 214}, {214, 724}, {450, 706}, {470, 838}, {358, 818}, {104, 820}}) {
    board.shaded_box(place.x, place.y, 20, 84, 5, kYellow, {164, 148, 82});
  }
  board.shaded_box(258, 770, 84, 20, 5, kYellow, {164, 148, 82});
  board.shaded_box(334, 948, 94, 24, 5, kYellow, {164, 148, 82});
  board.shaded_box(348, 640, 76, 16, 6, {224, 120, 40}, {170, 82, 24});
  board.disc({262, 864}, 27, {186, 186, 182}); // the tape receiver's trimmer
  board.disc({262, 864}, 11, {206, 178, 90});
  board.box(251, 861, 22, 6, 1, {90, 80, 50});
  for (int row = 0; row < 5; ++row) {
    board.resistor(618, 340 + row * 17, 52);
    board.resistor(520, 412 + row * 14, 40);
    board.resistor(300, 708 + row * 12, 44);
    board.resistor(110, 690 + row * 22, 44);
  }

  // the display behind its black window, and the keypad's plate
  board.box(480, 494, 246, 78, 3, {8, 8, 10});
  board.shaded_box(484, 498, 238, 70, 2, {46, 9, 11}, {24, 5, 7});
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    constexpr double kPitch = 36;
    constexpr double kGap = 12; // between the address and the data
    BoardPanel::Digit shape;
    shape.centre = {508 + static_cast<double>(digit) * kPitch + (digit >= 4 ? kGap : 0), 533};
    shape.height = 42;
    panel.add_digit(shape);
  }
  board.shaded_box(500, 604, 232, 350, 6, {30, 30, 33}, {16, 16, 18});

  boards::PadLook look;
  look.left = 512;
  look.top = 658;
  look.pitch_x = 54;
  look.pitch_y = 49;
  look.width = 46;
  look.height = 38;
  look.plain = {{38, 38, 42}, {244, 244, 240}};
  look.modifier = look.plain;
  look.accent = look.plain;
  add_pad(panel, keyboard_rows(), look);

  BoardPanel::Key step;
  step.control = "Switch SST";
  step.kind = BoardPanel::Key::Kind::Slide;
  step.x = look.left + 3 * look.pitch_x;
  step.y = look.top + 8;
  step.width = look.width;
  step.height = 22;
  board.text("SST", {step.x + 12, step.y - 8}, 9, kPrint);
  board.text("ON", {step.x + 38, step.y - 8}, 9, kPrint);
  panel.add_key(step);
}

// ---- the machine ----

class Kim1;

struct Link {
  Kim1* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  if (!devices::is_kim_tape(image)) {
    throw devices::TapeFormatError("The KIM-1 takes .kim tape files, and WAV or CSW recordings.");
  }
  return devices::read_kim_tape(image);
}

class Kim1 final : public BoardMachine {
  using Cpu = devices::M6502<Link>;
  friend Link;

public:
  explicit Kim1(const CoreCreateParams& params)
      : BoardMachine({"KIM-1", "kim1", kClockHz, kFrameCycles, kDigits, static_cast<int>(kDigits) + 1, kPictureWidth,
                      kPictureHeight, kBoardGreen},
                     keyboard_rows(), {"kim", "hex", "ptp", "txt", "bin", "prg"}, read_program),
        memory_(memory_of(params.sync_settings.get_string("ram"))), link_{this},
        cpu_(link_, devices::M6502Variant::Nmos6502), cassette_({"kim"}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        stop_key_(keyboard_.key_index("Key ST")), reset_key_(keyboard_.key_index("Key RS")),
        step_key_(keyboard_.key_index("Switch SST")) {
    load_rom(params, "kim1.6530_003", 0);
    load_rom(params, "kim1.6530_002", kRomSize);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(small_ram_domain_);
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
    if (step_.sample(keyboard_.pressed(step_key_))) {
      set_switch("Switch SST", step_.on());
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    const bool stop = keyboard_.pressed(stop_key_);
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < kFrameCycles) {
      const bool playing = cassette_.playing();
      if (playing) {
        receiver_.sample(cassette_.ear(), clock_);
      }
      ports_.tick();
      keys_.tick();
      if (!stopped) {
        debug_.tick();
        // The SST switch stops the CPU after each instruction that it fetches from outside the monitor.
        cpu_.set_nmi(stop || (step_.on() && cpu_.sync() && (cpu_.address() & kDecoded) < kKeyRom));
      }
      advance_clock(1);
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("kim1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("small_ram", std::span(small_ram_));
      cpu_.sync_state(archive);
      ports_.sync_state(archive, "6530-003");
      keys_.sync_state(archive, "6530-002");
      receiver_.sync_state(archive);
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      step_.sync_state(archive, "step");
      archive.sync("reset_key_held", reset_key_held_);
    });
    set_switch("Switch SST", step_.on());
  }

private:
  enum class Memory { Kit, Sockets, Expanded };

  static Memory memory_of(const std::string& setting) {
    return setting == "1" ? Memory::Kit : setting == "5" ? Memory::Sockets : Memory::Expanded;
  }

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

  void load_rom(const CoreCreateParams& params, const char* id, std::size_t at) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error(std::string("The KIM-1 needs its firmware (") + id + "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin() + static_cast<std::ptrdiff_t>(at));
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    small_ram_.fill(0);
    step_.set(false);
    set_switch("Switch SST", false);
    cpu_.power_on();
    restart_board();
    reset_line();
  }
  void reset_line() override {
    ports_.reset();
    keys_.reset();
    cpu_.reset_now();
    update_ports();
  }

  // The program's bytes, its start on the display for GO, and the two vectors that the manual has its reader key in
  // before any program is run.
  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    put_word(kPointer, program.start.value_or(program.blocks.front().address));
    for (const std::uint16_t vector : {kNmiVector, kIrqVector}) {
      if (peek(vector) == 0 && peek(static_cast<std::uint16_t>(vector + 1)) == 0) {
        put_word(vector, kMonitorEntry);
      }
    }
  }
  void put_word(std::uint16_t address, std::uint16_t value) {
    poke(address, static_cast<std::uint8_t>(value & 0xFF));
    poke(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8));
  }

  // ---- memory ----
  // The place in ram_ of an address outside the board's own chips, or nothing there.
  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    if (memory_ == Memory::Expanded && address >= kExpansion && address < kExpansionEnd) {
      return true;
    }
    const std::uint16_t decoded = address & kDecoded;
    return decoded < (memory_ == Memory::Kit ? kSockets : kSocketsEnd);
  }
  [[nodiscard]] std::uint16_t place(std::uint16_t address) const {
    const bool board = memory_ != Memory::Expanded || address < kExpansion || address >= kExpansionEnd;
    return board ? address & kDecoded : address;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_ram(address)) {
      return ram_[place(address)];
    }
    const std::uint16_t decoded = address & kDecoded;
    if (decoded >= kTapeRom) {
      return rom_[decoded - kTapeRom];
    }
    if (decoded >= kIoRam) {
      return small_ram_[decoded - kIoRam];
    }
    if (decoded >= kIo) {
      return ((decoded & kFirst6530) != 0 ? keys_ : ports_).peek(static_cast<std::uint8_t>(decoded & 0x0F));
    }
    return 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::uint16_t decoded = address & kDecoded;
    if (is_ram(address)) {
      ram_[place(address)] = value;
    } else if (decoded >= kIoRam && decoded < kTapeRom) {
      small_ram_[decoded - kIoRam] = value;
    }
  }

  std::uint8_t read_memory(std::uint16_t address) {
    debug_.ram_access(address, false);
    const std::uint16_t decoded = address & kDecoded;
    if (decoded < kIo || decoded >= kIoRam || is_ram(address)) {
      return peek(address);
    }
    if ((decoded & kFirst6530) == 0) {
      return ports_.read(static_cast<std::uint8_t>(decoded & 0x0F));
    }
    update_inputs();
    return keys_.read(static_cast<std::uint8_t>(decoded & 0x0F));
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    debug_.ram_access(address, true);
    const std::uint16_t decoded = address & kDecoded;
    if (decoded < kIo || decoded >= kIoRam || is_ram(address)) {
      poke(address, value);
      return;
    }
    debug_.port_write(decoded, value);
    ((decoded & kFirst6530) != 0 ? keys_ : ports_).write(static_cast<std::uint8_t>(decoded & 0x0F), value);
    update_ports();
  }

  // ---- the ports ----
  // What the 74145 decodes from PB1 to PB4: 0 to 2 are rows of keys, 3 is the teleprinter's jumper, 4 to 9 the digits.
  [[nodiscard]] unsigned selected() const { return (keys_.port_b() >> 1) & 0x0F; }

  void update_inputs() {
    constexpr unsigned kKeyRows = 3;
    std::uint8_t pins = 0xFF;
    if (selected() < kKeyRows) {
      polled_ = true;
      pins = static_cast<std::uint8_t>(~keyboard_.line(selected()));
    }
    keys_.set_port_a(pins);
    keys_.set_port_b(receiver_.low_tone() ? 0xFF : static_cast<std::uint8_t>(~kTape));
  }
  void update_ports() {
    constexpr unsigned kFirstDigit = 4;
    const unsigned digit = selected();
    const std::uint32_t chosen =
        digit >= kFirstDigit && digit < kFirstDigit + kDigits ? 1u << (digit - kFirstDigit) : 0;
    digits_.show(clock_, chosen, keys_.port_a() & 0x7Fu);
    const std::uint8_t port_b = keys_.port_b();
    cassette_.output((port_b & kTapeOutEnable) != 0 && (port_b & kTape) != 0 && (keys_.direction_b() & kTape) != 0);
    // The loudspeaker of The First Book of KIM's music programs, on the application connector's PA0.
    speaker_.set_level(synth_, sound_time(), (ports_.port_a() & 1) != 0);
  }

  const Memory memory_;
  std::array<std::uint8_t, 0x10000> ram_{}; // as the addresses go; only what is_ram() says is there
  std::array<std::uint8_t, kSmallRam> small_ram_{};
  std::array<std::uint8_t, 2 * kRomSize> rom_{};

  Link link_;
  Cpu cpu_;
  devices::Mos6530 ports_{devices::Mos6530::Part::Rriot6530};
  devices::Mos6530 keys_{devices::Mos6530::Part::Rriot6530};
  boards::KimReceiver receiver_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain small_ram_domain_{"6530 RAM", std::span(small_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};

  const std::size_t stop_key_;
  const std::size_t reset_key_;
  const std::size_t step_key_;
  boards::Toggle step_;
  bool reset_key_held_ = false;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }

class Kim1Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "MOS ");
    list.push_back({"kim1-kit",
                    "MOS KIM-1 as sold",
                    "The board alone, with its 1K of memory.",
                    {{"model", std::string("kim1")}, {"ram", std::string("1")}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"kim1",
                                "",
                                "KIM-1",
                                "KIM-1",
                                "Vitrine contributors",
                                "The 6502's first computer: a board with six digits and a keypad, programmed in "
                                "hexadecimal.",
                                "MOS Technology",
                                1976};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "six 7-segment digits", "one-bit, on a port", "1K, up to 57K",
         "cassette, two MOS 6530s"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "kim1", {{"kim1", "KIM-1"}});
      schema.add_enum("ram", "Memory",
                      "The board's 1K; with the 4K that its address decoder leaves room for; or with expansion boards "
                      "as well, from 2000 to DFFF.",
                      "5", {{"1", "1K"}, {"5", "5K"}, {"53", "53K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume",
                     "A loudspeaker on the application connector (PA0), as The First Book of KIM adds it.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"kim1.6530_002",
         "6530-002: the keypad and display monitor",
         true,
         {{"054f7f6989af3a59462ffb0372b6f56f307b5362", kRomSize, "6530-002"}}},
        {"kim1.6530_003",
         "6530-003: the cassette routines",
         true,
         {{"60b6e48f35fe4899e29166641bac3e81e3b9d220", kRomSize, "6530-003"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Kim1>(params); }
};

} // namespace

const emu::CoreFactory& kim1_factory() {
  static const Kim1Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
