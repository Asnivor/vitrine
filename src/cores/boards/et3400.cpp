// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/heathzenith/et3400.cpp (BSD-3-Clause, Robbbert, Mark Garlanger), for the wiring of the
// keys and the display
// Modifications: written anew as a machine of Vitrine's

// Heathkit's ET-3400 Microprocessor Trainer (1976) and the ET-3400A (1981): a 6800 with 1K of monitor, 256 or 512 bytes
// of RAM, six digits and seventeen keys, in a case with a breadboard for the course's experiments.
//
//   0000-00FF  RAM; the monitor has its own from 00CC
//   0100-01FF  RAM in the second pair of sockets (always there in the ET-3400A)
//   C0xx       the keys, read: A0 to A2 low choose the columns, a pressed key reads 0
//   C1xx       the display, written: A4 to A6 choose the digit (6 at the left to 1), A0 to A2 the segment
//              (0 = g to 6 = a, 7 = the point), and D0 = 1 lights it. Each segment has a latch of its own.
//   FC00-FFFF  the monitor
//
// RESET is not one of the scanned keys: it holds the processor's reset line.
//
// The ET-3400's clock is an RC oscillator of about 500 kHz; the ET-3400A has a 6808 with a 4 MHz crystal, 1 MHz.
//
// See docs/et3400.md.

#include "cores/boards/et3400.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/m6800_debug.h"
#include "devices/cpu/m6801/m6801.h"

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

constexpr int kFramesASecond = 60;
constexpr std::size_t kRomSize = 0x400;
constexpr std::size_t kMaxRam = 0x200;
constexpr std::uint16_t kRom = 0xFC00;
constexpr std::size_t kDigits = 6;

[[nodiscard]] bool is_a(const SettingsValues& sync) { return sync.get_string("model") == "et3400a"; }
[[nodiscard]] int clock_of(const SettingsValues& sync) { return is_a(sync) ? 1'000'000 : 500'000; }

// ---- the keys ----

MatrixKey key(const char* control, const char* label, const char* second, int column, int bit, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.shifted = second;
  made.line = column;
  made.bit = bit;
  made.host = host;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  return {
      {{key("Key D", "D", "DO", 0, 0, "D"), key("Key E", "E", "EXAM", 1, 0, "E"), key("Key F", "F", "FWD", 2, 0, "F")},
       0.0f},
      {{key("Key A", "A", "AUTO", 0, 1, "A"), key("Key B", "B", "BACK", 1, 1, "B"),
        key("Key C", "C", "CHAN", 2, 1, "C")},
       0.0f},
      {{key("Key 7", "7", "RTI", 0, 2, "7, Keypad 7"), key("Key 8", "8", "SS", 1, 2, "8, Keypad 8"),
        key("Key 9", "9", "BR", 2, 2, "9, Keypad 9")},
       0.0f},
      {{key("Key 4", "4", "INDEX", 0, 3, "4, Keypad 4"), key("Key 5", "5", "CC", 1, 3, "5, Keypad 5"),
        key("Key 6", "6", "SP", 2, 3, "6, Keypad 6")},
       0.0f},
      {{key("Key 1", "1", "ACCA", 0, 4, "1, Keypad 1"), key("Key 2", "2", "ACCB", 1, 4, "2, Keypad 2"),
        key("Key 3", "3", "PC", 2, 4, "3, Keypad 3")},
       0.0f},
      {{key("Key 0", "0", "", 0, 5, "0, Keypad 0"),
        key("Key RESET", "RESET", "", -1, 0, "Backspace", MatrixKey::kAccent)},
       0.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 1120;
constexpr int kPictureHeight = 780;
constexpr Colour kCase{40, 72, 150};
constexpr Colour kBoard{236, 236, 228};
constexpr Colour kPrint{30, 30, 34};

void draw_board(BoardPanel& panel, bool a) {
  Drawing& board = panel.board();
  // the blue case, its black strip with the mains switch, and the white board
  board.shaded_box(0, 0, kPictureWidth, kPictureHeight, 14, {52, 88, 170}, kCase);
  board.shaded_box(70, 28, 980, 84, 4, {30, 30, 34}, {16, 16, 18});
  board.disc({150, 70}, 6, {150, 24, 18});
  board.shaded_box(196, 54, 62, 32, 3, {70, 70, 74}, {40, 40, 44});
  board.text("HEATHKIT", {390, 70}, 24, {226, 226, 220});
  board.text("microcomputer learning system", {740, 70}, 13, {200, 200, 196});
  board.box(56, 134, 1008, 616, 4, kBoard);

  // the chips, with what the print calls them
  board.chip(280, 250, 250, 62, 20, a ? "MC6808" : "MC6800");
  board.text("CPU", {405, 226}, 12, kPrint);
  board.chip(100, 170, 100, 36, 9, "2112");
  board.chip(214, 170, 100, 36, 9, "2112");
  board.text("RAM (0000)", {150, 222}, 10, kPrint);
  board.chip(340, 170, 100, 36, 9, a ? "2114" : "2112");
  board.chip(454, 170, 100, 36, 9, a ? "2114" : "2112");
  board.text("RAM (0100)", {392, 152}, 10, kPrint);
  board.chip(596, 262, 150, 50, 12, "MONITOR");
  board.text("ROM (FC00)", {670, 246}, 10, kPrint);
  board.text(a ? "Model ET-3400A" : "Model ET-3400", {640, 346}, 17, kPrint);
  for (int buffer = 0; buffer < 3; ++buffer) {
    board.chip(300 + buffer * 130.0, 400, 38, 96, 8, "");
  }
  board.text("Address Buffers", {520, 386}, 10, kPrint);
  board.chip(96, 300, 38, 84, 7, "");
  board.chip(160, 300, 38, 84, 7, "");
  board.text("Data I/O", {140, 284}, 10, kPrint);

  // the display at the top right: six digits, each in its own red window
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    const double x = 650 + static_cast<double>(digit) * 64;
    board.shaded_box(x - 24, 150, 48, 70, 3, {74, 10, 8}, {46, 6, 5});
    BoardPanel::Digit shape;
    shape.centre = {x, 185};
    shape.height = 50;
    shape.colour = {255, 56, 34};
    panel.add_digit(shape);
  }

  // the experiments' lamps and switches, and the breadboard
  for (int lamp = 0; lamp < 8; ++lamp) {
    board.disc({104 + lamp * 22.0, 470}, 6, {150, 30, 24});
    board.shaded_box(96 + lamp * 22.0, 492, 16, 50, 2, {250, 250, 244}, {196, 196, 188});
  }
  board.chip(96, 580, 130, 36, 8, "");
  board.box(282, 548, 480, 164, 3, {226, 220, 200});
  for (int strip = 0; strip < 2; ++strip) {
    for (int row = 0; row < 5; ++row) {
      for (int hole = 0; hole < 45; ++hole) {
        board.box(294 + hole * 10.2, 560 + strip * 82 + row * 13.0, 4, 4, 0, {96, 92, 80});
      }
    }
  }
  board.box(282, 626, 480, 6, 0, {200, 194, 174});
  board.shaded_box(330, 722, 300, 20, 2, {26, 40, 110}, {18, 28, 80}); // the experiments' connector

  // the keys, black with white legends, on their own black block
  board.shaded_box(800, 290, 240, 450, 6, {34, 34, 38}, {18, 18, 20});
  boards::PadLook look;
  look.left = 814;
  look.top = 302;
  look.pitch_x = 72;
  look.pitch_y = 72;
  look.width = 64;
  look.height = 62;
  look.plain = {{46, 46, 50}, {240, 240, 236}};
  look.accent = {{46, 46, 50}, {240, 240, 236}};
  add_pad(panel, keyboard_rows(), look);
}

// ---- the machine ----

class Et3400 final : public BoardMachine {
  using Cpu = devices::M6800<Et3400>;
  friend Cpu;

public:
  explicit Et3400(const CoreCreateParams& params)
      : BoardMachine({is_a(params.sync_settings) ? "ET-3400A" : "ET-3400", "et3400", clock_of(params.sync_settings),
                      clock_of(params.sync_settings) / kFramesASecond, kDigits, 1, kPictureWidth, kPictureHeight,
                      kCase},
                     keyboard_rows(), {"hex", "txt", "bin"}, read_program),
        frame_cycles_now_(clock_of(params.sync_settings) / kFramesASecond),
        ram_size_(is_a(params.sync_settings) || params.sync_settings.get_string("ram") == "512" ? kMaxRam
                                                                                                : kMaxRam / 2),
        cpu_(*this), debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        reset_key_(keyboard_.key_index("Key RESET")) {
    const auto rom = params.firmware ? params.firmware("et3400.monitor") : std::nullopt;
    // The ET-3400A's 2K chip has the monitor in its upper half, and only that half is chosen.
    if (!rom || (rom->size() != kRomSize && rom->size() != 2 * kRomSize)) {
      throw std::runtime_error("The ET-3400 needs its monitor (et3400.monitor): see the firmware manager.");
    }
    std::copy(rom->end() - kRomSize, rom->end(), rom_.begin());

    add_power_buttons();
    draw_board(panel_, is_a(params.sync_settings));
    finish_panel();
    attach_program_slot();
    ram_domain_ = ByteSpanDomain{"RAM", std::span(ram_).first(ram_size_)};
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(rom_domain_);
    add_domain(display_domain_);
    offer_debugger(debug_);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset_key_held_ && !reset) {
      reset_line(); // the processor starts when the key is let go
    }
    reset_key_held_ = reset;
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_now_) {
      advance_clock(stopped ? frame_cycles_now_ - frame_cycle_ : static_cast<int>(cpu_.step()));
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("et3400", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("latches", std::span(latches_));
      cpu_.sync_state(archive);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return program_or_bytes(image, 0);
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    // The latches come up as they like; ours come up dark.
    latches_.fill(0);
    show_digits();
    restart_board();
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override { cpu_.reset(); }

  // The program is in memory as if keyed in; DO and its address run it.
  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_size_) {
      return ram_[address];
    }
    return address >= kRom ? rom_[address - kRom] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_size_) {
      ram_[address] = value;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if ((address & 0xFF00) == 0xC000) {
      polled_ = true;
      std::uint32_t pressed = 0;
      for (unsigned column = 0; column < 3; ++column) {
        if ((address & (1u << column)) == 0) {
          pressed |= keyboard_.line(column);
        }
      }
      return static_cast<std::uint8_t>(~pressed);
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if ((address & 0xFF00) == 0xC100) {
      debug_.port_write(address, value);
      const unsigned digit = (address >> 4) & 7;
      if (digit >= 1 && digit <= kDigits) {
        const unsigned latch = address & 7;
        const auto segment = static_cast<std::uint8_t>(1u << (latch == 7 ? 7 : 6 - latch));
        std::uint8_t& lit = latches_[kDigits - digit];
        lit = static_cast<std::uint8_t>((value & 1) != 0 ? lit | segment : lit & ~segment);
        digits_.hold(kDigits - digit, lit);
      }
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t /*vector*/) { debug_.interrupt(); }

  void show_digits() {
    for (std::size_t digit = 0; digit < kDigits; ++digit) {
      digits_.hold(digit, latches_[digit]);
    }
  }

  const int frame_cycles_now_;
  const std::size_t ram_size_;
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kMaxRam> ram_{};
  std::array<std::uint8_t, kDigits> latches_{}; // the digits from the left, a to g and the point from bit 0
  Cpu cpu_;
  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  const std::size_t reset_key_;
  bool reset_key_held_ = false;
};

class Et3400Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Heathkit ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"et3400",
                                "",
                                "ET-3400",
                                "ET-3400",
                                "Vitrine contributors",
                                "Heathkit's trainer for the 6800: six digits, seventeen keys and a breadboard.",
                                "Heathkit",
                                1976};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"et3400", "Motorola 6800, about 500 kHz", "six 7-segment digits", "none", "256 or 512 bytes", "the keys"},
        {"et3400a", "Motorola 6808, 1 MHz", "six 7-segment digits", "none", "512 bytes", "the keys"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "et3400", {{"et3400", "ET-3400"}, {"et3400a", "ET-3400A"}});
      schema.add_enum("ram", "RAM", "The ET-3400's second pair of memory chips; the ET-3400A always has them.", "512",
                      {{"256", "256 bytes"}, {"512", "512 bytes"}});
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
        {"et3400.monitor",
         "Monitor",
         true,
         {{"38b655de7393d7a92b08276f7c14a99eaa2a4a9f", kRomSize, "ET-3400 monitor"},
          {"e34cf4a92e3732ea7e6292762d96e880bbc86f22", 2 * kRomSize, "ET-3400A monitor (444-76)"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Et3400>(params);
  }
};

} // namespace

const emu::CoreFactory& et3400_factory() {
  static const Et3400Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
