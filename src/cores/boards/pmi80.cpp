// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/tesla/pmi80.cpp (BSD-3-Clause, Robbbert), for the wiring of the keys
// Modifications: written anew as a machine of Vitrine's; the tape's receiver follows the monitor's listing

// The Tesla PMI-80 (1982), the "školský mikropočítač" of Czechoslovak schools: an MHB8080A in a yellow box, with 1K of
// monitor, 1K of RAM, nine digits of a pocket calculator's display and 25 keys.
//
//   0000-03FF  the monitor
//   0400-07FF  a socket for a second ROM: empty, or a program file of a kilobyte
//   1C00-1FFF  RAM; the monitor has its variables from 1FD9
//
//   F8-FB  the 8255 of the keys, the digits and the tape
//     port A  the segments, active low; bits 6 and 7 are the tape output too
//     port C  bits 0 to 3 out: the digit, which is also the column of keys, counted down from 15;
//             bits 4 to 6 in: the three rows; bit 7 in: whether there is a tone on the tape
//   F4-F7  the second 8255, the user's
//
// The tape: a tone of 5.6 kHz or none, in thirds of a bit: always a tone, then a tone for a 1, then never. The receiver
// is a detector that holds for a moment after the last wave. (The monitor takes the first bit together with the leader
// before it, and its eight-bit count only comes out right if the detector holds for between 0.6 and 1.4 ms.)
//
// See docs/pmi80.md.

#include "cores/boards/pmi80.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/i8080_debug.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/ppi8255/ppi8255.h"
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
using boards::Point;

constexpr int kClockHz = 1'111'111; // a 10 MHz crystal, divided by nine in the MH8224
constexpr int kFrameCycles = kClockHz / 50;

constexpr std::size_t kRomSize = 0x400;
constexpr std::size_t kRamSize = 0x400;
constexpr std::uint16_t kDecoded = 0xDFFF; // A13 isn't connected
constexpr std::uint16_t kSocket = 0x0400;  // a second ROM
constexpr std::uint16_t kRam = 0x1C00;
constexpr std::uint16_t kProgramCounter = 0x1FE2; // the monitor's, which EX shows first
constexpr std::uint8_t kRestart7 = 0xFF;

constexpr std::size_t kDigits = 9;
constexpr std::int64_t kDetectorHold = kClockHz / 1000;

// ---- the keys ----

// A key's column is numbered as the digit that is lit with it, 0 at the left.
MatrixKey key(const char* control, const char* label, const char* second, int digit, int row, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = second;
  made.line = digit;
  made.bit = row;
  made.host = host;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  return {
      {{key("Key RE", "RE", "", -1, 0, "Backspace", kModifier), key("Key I", "I", "", -1, 0, "I", kModifier),
        key("Key EX", "EX", "", 3, 2, "G", kModifier), key("Key R", "R", "", 3, 1, "R", kModifier),
        key("Key BR", "BR", "", 4, 0, "Q", kModifier)},
       0.0f},
      {{key("Key C", "C", "", 5, 2, "C"), key("Key D", "D", "DE", 4, 2, "D"), key("Key E", "E", "", 5, 1, "E"),
        key("Key F", "F", "", 4, 1, "F"), key("Key M", "M", "", 5, 0, "M", kModifier)},
       0.0f},
      {{key("Key 8", "8", "SP", 2, 2, "8, Keypad 8"), key("Key 9", "9", "HL", 6, 2, "9, Keypad 9"),
        key("Key A", "A", "AF", 2, 1, "A"), key("Key B", "B", "BC", 6, 1, "B"),
        key("Key L", "L", "", 2, 0, "L", kModifier)},
       0.0f},
      {{key("Key 4", "4", "", 1, 2, "4, Keypad 4"), key("Key 5", "5", "", 7, 2, "5, Keypad 5"),
        key("Key 6", "6", "", 1, 1, "6, Keypad 6"), key("Key 7", "7", "", 7, 1, "7, Keypad 7"),
        key("Key S", "S", "", 1, 0, "S", kModifier)},
       0.0f},
      {{key("Key 0", "0", "", 0, 2, "0, Keypad 0"), key("Key 1", "1", "", 8, 2, "1, Keypad 1"),
        key("Key 2", "2", "", 0, 1, "2, Keypad 2"), key("Key 3", "3", "", 8, 1, "3, Keypad 3"),
        key("Key =", "=", "", 8, 0, "Return, Keypad Enter, =", kModifier)},
       0.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 1120;
constexpr int kPictureHeight = 780;
constexpr Colour kBoardGreen{112, 120, 72};
constexpr Colour kTrack{152, 156, 110};
constexpr Colour kPrint{240, 240, 230};
constexpr Colour kBox{246, 208, 30};

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  // the yellow box, its foam, and the board in it
  board.box(0, 0, kPictureWidth, kPictureHeight, 0, kBox);
  board.box(26, 26, kPictureWidth - 52, kPictureHeight - 52, 10, {244, 242, 234});
  board.box(66, 62, kPictureWidth - 132, kPictureHeight - 124, 4, kBoardGreen);
  board.tracks({90, 330}, {700, 350}, 9, 9, kTrack);
  board.tracks({90, 520}, {500, 560}, 8, 9, kTrack);
  for (const Point corner : {Point{88, 84}, Point{1032, 84}, Point{88, 696}, Point{1032, 696}}) {
    board.disc(corner, 15, {20, 20, 22});
    board.disc(corner, 5, {90, 90, 94});
  }
  constexpr Colour kSocket{20, 104, 72};
  const auto socketed = [&board, kSocket](double x, double y, double width, double height, int pins, const char* name) {
    board.box(x - 8, y - 9, width + 16, height + 18, 2, kSocket);
    board.chip(x, y, width, height, pins, name);
  };
  socketed(110, 180, 230, 62, 20, "MHB8080A");
  socketed(372, 160, 170, 62, 14, "MH8228");
  socketed(130, 400, 170, 56, 12, "MHB8708");
  socketed(566, 210, 210, 62, 20, "MHB8255A");
  socketed(566, 330, 230, 62, 20, "MHB8255A");
  board.chip(110, 110, 96, 34, 8, "MH8224");
  board.chip(240, 110, 96, 34, 8, "MH3205");
  board.chip(360, 320, 34, 84, 8, "");
  socketed(420, 290, 100, 38, 9, "MHB2114");
  socketed(420, 356, 100, 38, 9, "MHB2114");
  board.chip(700, 108, 34, 84, 8, "MH1082");
  board.chip(560, 116, 96, 32, 7, "MH7400");
  board.disc({450, 112}, 30, {176, 178, 180}); // the tape recorder's socket
  board.disc({450, 112}, 21, {34, 34, 36});
  board.box(566, 440, 250, 34, 2, {34, 116, 82}); // the two connectors
  for (int pin = 0; pin < 24; ++pin) {
    board.box(573 + pin * 10, 446, 5, 22, 1, {200, 176, 96});
  }
  board.shaded_box(470, 560, 270, 46, 3, {36, 36, 38}, {18, 18, 20});
  for (const double x : {190.0, 226.0, 262.0}) {
    board.shaded_box(x, 560, 26, 76, 9, {232, 110, 126}, {180, 70, 90});
  }
  for (int row = 0; row < 4; ++row) {
    board.resistor(220 + row * 78, 78, 60);
  }
  for (int part = 0; part < 8; ++part) {
    board.resistor(780 + (part % 4) * 62, 92 + (part / 4) * 16, 46);
  }
  board.text("PMI-80", {660, 88}, 25, kPrint);

  // the display, small digits under a red cover, and the keypad on its grey plate
  board.box(774, 130, 270, 74, 3, {150, 26, 18});
  board.shaded_box(780, 136, 258, 62, 2, {92, 12, 8}, {58, 6, 5});
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {800 + static_cast<double>(digit) * 27.4, 167};
    shape.height = 31;
    shape.colour = {255, 70, 40};
    panel.add_digit(shape);
  }
  board.box(764, 250, 290, 330, 4, {168, 170, 166});
  boards::PadLook look;
  look.left = 776;
  look.top = 264;
  look.pitch_x = 54.5;
  look.pitch_y = 62;
  look.width = 48;
  look.height = 48;
  look.plain = {{54, 56, 62}, {240, 240, 236}};
  look.modifier = {{62, 142, 204}, {250, 250, 250}};
  add_pad(panel, keyboard_rows(), look);
}

// ---- the machine ----

class Pmi80;

struct Link {
  Pmi80* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t address, bool interrupt);
};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The PMI-80's tapes are WAV or CSW recordings.");
}

class Pmi80 final : public BoardMachine {
  using Cpu = devices::I8080<Link>;
  friend Link;

  // The first 8255's pins.
  struct Ports {
    Pmi80& machine_;
    int ppi_port_a_input() { return 0xFF; }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return machine_.read_keys(); }
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*value*/, bool /*lower*/, bool /*upper*/) {}
  };
  // The second's, with nothing connected.
  struct UserPorts {
    int ppi_port_a_input() { return 0xFF; }
    int ppi_port_b_input() { return 0xFF; }
    int ppi_port_c_pins() { return 0xFF; }
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*value*/, bool /*lower*/, bool /*upper*/) {}
  };

public:
  explicit Pmi80(const CoreCreateParams& params)
      : BoardMachine({"PMI-80", "pmi80", kClockHz, kFrameCycles, kDigits, static_cast<int>(kDigits) + 1, kPictureWidth,
                      kPictureHeight, kBoardGreen},
                     keyboard_rows(), {"hex", "txt", "bin"}, read_program),
        link_{this}, cpu_(link_), ports_{*this}, ppi_(ports_), user_ppi_(user_ports_),
        cassette_({}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        reset_key_(keyboard_.key_index("Key RE")), interrupt_key_(keyboard_.key_index("Key I")) {
    const auto rom = params.firmware ? params.firmware("pmi80.monitor") : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error("The PMI-80 needs its monitor (pmi80.monitor): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), rom_.begin());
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
    cpu_.set_interrupt(keyboard_.pressed(interrupt_key_), kRestart7);
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < kFrameCycles) {
      if (stopped) {
        advance_clock(kFrameCycles - frame_cycle_);
      } else {
        advance_clock(static_cast<int>(cpu_.step()));
      }
      listen();
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("pmi80", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      if (archive.section_version() >= 2) {
        archive.sync_array("socket", std::span(socket_));
      }
      cpu_.sync_state(archive);
      archive.section("ppi", 1, [&] { ppi_.sync_state(archive); });
      archive.section("user_ppi", 1, [&] { user_ppi_.sync_state(archive); });
      cassette_.sync_state(archive);
      archive.sync("ear", ear_);
      archive.sync("last_edge", last_edge_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    // The monitor keeps some of the RAM's kilobyte, so a program of a whole one is for the ROM socket.
    return program_or_bytes(image, image.size() == kRomSize ? kSocket : kRam);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    socket_.fill(0xFF);
    last_edge_ = clock_ - kDetectorHold;
    restart_board();
    reset_line();
  }
  void reset_line() override {
    ppi_.reset();
    user_ppi_.reset();
    cpu_.reset();
    update_outputs();
  }

  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        const auto address = static_cast<std::uint16_t>(block.address + index);
        if (in_socket(address)) {
          socket_[address & (kRomSize - 1)] = block.data[index];
        } else {
          poke(address, block.data[index]);
        }
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    poke(kProgramCounter, static_cast<std::uint8_t>(start & 0xFF));
    poke(kProgramCounter + 1, static_cast<std::uint8_t>(start >> 8));
  }

  // ---- memory ----
  static bool in_ram(std::uint16_t address) {
    const std::uint16_t decoded = address & kDecoded;
    return decoded >= kRam && decoded < kRam + kRamSize;
  }
  static bool in_socket(std::uint16_t address) { return (address & kDecoded & ~(kRomSize - 1)) == kSocket; }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (in_ram(address)) {
      return ram_[address & (kRamSize - 1)];
    }
    if (in_socket(address)) {
      return socket_[address & (kRomSize - 1)];
    }
    const std::uint16_t decoded = address & kDecoded;
    return decoded < kRomSize ? rom_[decoded] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (in_ram(address)) {
      ram_[address & (kRamSize - 1)] = value;
    }
  }

  // ---- the ports ----
  std::uint8_t read_port(std::uint8_t port) {
    switch (port & 0x0C) {
    case 0x04:
      return static_cast<std::uint8_t>(user_ppi_.read(port & 3));
    case 0x08:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if ((port & 0x0C) == 0x04) {
      user_ppi_.write(port & 3, value);
    } else if ((port & 0x0C) == 0x08) {
      ppi_.write(port & 3, value);
      update_outputs();
    }
  }
  [[nodiscard]] unsigned digit() const { return (ppi_.dir_cl_input() ? 0u : ~unsigned{ppi_.port_c_latch()}) & 0x0F; }

  int read_keys() {
    polled_ = true;
    const std::uint32_t rows = digit() < kDigits ? keyboard_.line(digit()) : 0;
    const bool tone = clock_ - last_edge_ < kDetectorHold;
    return static_cast<int>((~rows & 7) << 4) | (tone ? 0x80 : 0) | 0x0F;
  }
  void update_outputs() {
    const auto segments = static_cast<unsigned>(~ppi_.port_a_bus() & 0x7F);
    digits_.show(clock_, digit() < kDigits ? 1u << digit() : 0, segments);
    constexpr int kTone = 0xC0;
    cassette_.output((ppi_.port_a_bus() & kTone) == kTone);
  }
  // The tape's detector.
  void listen() {
    if (!cassette_.playing()) {
      return;
    }
    const bool level = cassette_.ear();
    if (level != ear_) {
      ear_ = level;
      last_edge_ = clock_;
    }
  }

  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kRomSize> socket_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  Link link_;
  Cpu cpu_;
  Ports ports_;
  UserPorts user_ports_;
  devices::Ppi8255<Ports> ppi_;
  devices::Ppi8255<UserPorts> user_ppi_;
  Cassette cassette_;
  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};

  const std::size_t reset_key_;
  const std::size_t interrupt_key_;
  bool ear_ = false;
  std::int64_t last_edge_ = 0;
  bool reset_key_held_ = false;
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::instruction_start(std::uint16_t address, bool interrupt) {
  machine_->debug_.instruction(address, interrupt);
}

class Pmi80Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Tesla ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pmi80",
                                "",
                                "PMI-80",
                                "PMI-80",
                                "Vitrine contributors",
                                "A trainer used in Czechoslovak schools to teach 8080 programming.",
                                "Tesla",
                                1982};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Intel 8080 (MHB8080A), 1.11 MHz", "nine 7-segment digits", "none", "1K", "cassette, two 8255s"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "pmi80", {{"pmi80", "PMI-80"}});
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
        {"pmi80.monitor", "Monitor", true, {{"43153441070ed0572f33d2815635eb7bae878e38", kRomSize, "PMI-80 monitor"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pmi80>(params);
  }
};

} // namespace

const emu::CoreFactory& pmi80_factory() {
  static const Pmi80Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
