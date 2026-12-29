// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/tec1.cpp (BSD-3-Clause, Robbbert), for the ports' and the keys' wiring
// Modifications: written anew as a machine of Vitrine's

// The TEC-1 (1983), the Z80 trainer that Talking Electronics magazine of Melbourne sold as a kit, and the TEC-1A with
// the JMON monitor.
//
//   0000-07FF  the monitor
//   0800-0FFF  2K of RAM; the socket beside it and the expansion port fill up to 3FFF
//   3800-3FFF  JMON's utilities ROM
//
//   port 0     the key encoder, a 74C923; its "data available" is the NMI
//   port 1     the digits, a bit each, and the loudspeaker (bit 7, JMON's tape output too)
//   port 2     the segments
//   port 3     JMON's interface: bit 6 low while a key is down, bit 7 the tape input
//
// The clock is a 4049 with a trimmer, from about 250 kHz to 2 MHz: a TEC-1 plays its tunes as fast as it is set.
//
// See docs/tec1.md.

#include "cores/boards/tec1.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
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

constexpr int kFramesASecond = 60;      // there is no video: a frame is what a television's would be
constexpr int kJmonClockHz = 1'789'772; // a colour television's crystal, halved

constexpr std::size_t kRomSize = 0x800;
constexpr std::uint16_t kRam = 0x0800;
constexpr std::uint16_t kUtilities = 0x3800;
constexpr std::uint16_t kDecoded = 0x3FFF;

constexpr std::size_t kDigits = 6;
constexpr std::uint8_t kSpeaker = 0x80;

// ---- the keys ----

constexpr int kKeyRows = 5; // of the encoder, whose code is four times the row and the column

MatrixKey key(const char* control, const char* label, int column, int row, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.line = column;
  made.bit = row;
  made.host = host;
  made.look = look;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key AD", "AD", 3, 4, "Left, Keypad *", kModifier), key("Key 3", "3", 3, 0, "3, Keypad 3"),
        key("Key 7", "7", 3, 1, "7, Keypad 7"), key("Key B", "B", 3, 2, "B"), key("Key F", "F", 3, 3, "F")},
       1.4f},
      {{key("Key GO", "GO", 2, 4, "Return, Keypad Enter", kModifier), key("Key 2", "2", 2, 0, "2, Keypad 2"),
        key("Key 6", "6", 2, 1, "6, Keypad 6"), key("Key A", "A", 2, 2, "A"), key("Key E", "E", 2, 3, "E")},
       1.4f},
      {{key("Key -", "-", 1, 4, "Down, -, Keypad -", kModifier), key("Key 1", "1", 1, 0, "1, Keypad 1"),
        key("Key 5", "5", 1, 1, "5, Keypad 5"), key("Key 9", "9", 1, 2, "9, Keypad 9"), key("Key D", "D", 1, 3, "D")},
       1.4f},
      {{key("Key SHIFT", "SHIFT", -1, 0, "Left Shift, Right Shift", MatrixKey::kShift),
        key("Key +", "+", 0, 4, "Up, Space, Keypad Plus", kModifier), key("Key 0", "0", 0, 0, "0, Keypad 0"),
        key("Key 4", "4", 0, 1, "4, Keypad 4"), key("Key 8", "8", 0, 2, "8, Keypad 8"), key("Key C", "C", 0, 3, "C")},
       0.4f},
      {{key("Key RESET", "RESET", -1, 0, "R", kAccent)}, 0.4f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 1120;
constexpr int kPictureHeight = 760;
constexpr Colour kBoardGreen{70, 140, 116};
constexpr Colour kTrack{84, 156, 130};
constexpr Colour kPrint{240, 244, 240};
constexpr Colour kBluePrint{44, 74, 150};

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.tracks({120, 300}, {960, 330}, 8, 9, kTrack);
  board.tracks({120, 430}, {620, 450}, 6, 9, kTrack);
  board.text("TALKING ELECTRONICS COMPUTER", {500, 46}, 25, kPrint);
  board.text("TEC-1", {150, 112}, 48, kPrint);
  for (const Point corner : {Point{34, 34}, Point{1086, 34}, Point{34, 726}, Point{1086, 726}}) {
    board.hole(corner, 13);
  }
  // the ring printed round the loudspeaker
  board.disc({500, 470}, 104, kBluePrint);
  board.disc({500, 470}, 62, kBoardGreen);
  board.disc({500, 470}, 56, {34, 34, 38});
  board.disc({500, 470}, 40, {52, 52, 56});
  board.disc({500, 470}, 12, {26, 26, 28});

  board.chip(110, 250, 78, 210, 12, "8212");
  board.chip(262, 250, 78, 210, 12, "8212");
  board.chip(430, 90, 78, 210, 12, "MONITOR");
  board.chip(552, 90, 78, 210, 12, "6116");
  board.chip(674, 90, 78, 210, 12, "");
  board.chip(796, 76, 84, 290, 20, "Z80");
  board.chip(930, 80, 44, 130, 7, "4049");
  board.chip(930, 240, 44, 140, 8, "74LS138");
  board.chip(700, 340, 44, 140, 8, "74LS138");
  board.chip(640, 520, 160, 44, 10, "74C923");
  board.disc({1040, 96}, 20, {42, 104, 170}); // the speed trimmer
  board.box(1024, 92, 32, 7, 2, {220, 226, 232});
  board.text("SPEED", {1040, 134}, 13, kPrint);
  for (int row = 0; row < 4; ++row) {
    board.resistor(1006, 170 + row * 22, 62);
  }
  for (const Point place : {Point{400, 150}, Point{900, 60}, Point{640, 330}, Point{90, 200}}) {
    board.capacitor(place, 9);
  }
  board.capacitor({120, 600}, 30);
  board.text("2200MFD", {120, 646}, 10, kPrint);

  board.text("ADDRESS", {330, 592}, 17, kPrint);
  board.text("DATA", {548, 592}, 17, kPrint);
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    constexpr double kPitch = 58;
    constexpr double kGap = 14;
    const double x = 243 + static_cast<double>(digit) * kPitch + (digit >= 4 ? kGap : 0);
    board.box(x - 28, 608, 56, 82, 3, {196, 200, 202});
    board.box(x - 25, 611, 50, 76, 2, {88, 40, 40});
    BoardPanel::Digit shape;
    shape.centre = {x, 648};
    shape.height = 54;
    panel.add_digit(shape);
  }
  board.text("LED", {392, 552}, 10, kPrint);
  panel.add_lamp({{392, 530}, 9, {255, 250, 226}});

  board.box(770, 412, 326, 270, 4, kBluePrint);
  constexpr double kLeft = 784;
  constexpr double kTop = 426;
  constexpr double kPitch = 62;
  const auto rows = keyboard_rows();
  const auto add = [&panel](const MatrixKey& source, double x, double y, double width, const Colour& cap,
                            const Colour& ink) {
    BoardPanel::Key made;
    made.control = source.control;
    made.label = source.label;
    made.x = x;
    made.y = y;
    made.width = width;
    made.height = 50;
    made.cap = cap;
    made.ink = ink;
    panel.add_key(made);
  };
  constexpr Colour kWhite{236, 236, 230};
  constexpr Colour kBlack{24, 24, 26};
  constexpr Colour kBlue{66, 150, 184};
  constexpr Colour kRed{196, 52, 54};
  constexpr std::size_t kPadRows = 4;
  for (std::size_t row = 0; row < kPadRows; ++row) {
    const auto& keys = rows[row].keys;
    const std::size_t first = keys.size() - 5; // the shift key stands before the last row's
    for (std::size_t column = 0; column < 5; ++column) {
      const bool command = column == 0;
      add(keys[first + column], kLeft + static_cast<double>(column) * kPitch, kTop + static_cast<double>(row) * kPitch,
          50, command ? kWhite : kBlue, command ? kBlack : kWhite);
    }
  }
  add(rows[3].keys[0], 690, 628, 66, kBlack, kWhite);
  add(rows[4].keys[0], 620, 628, 66, kRed, kWhite);
}

// ---- the machine ----

enum class Monitor { Mon1, Mon2, Jmon };

struct Model {
  Monitor monitor;
  const char* firmware;
};
Model model_of(const SettingsValues& settings) {
  if (settings.get_string("model") == "tec1a") {
    return {Monitor::Jmon, "tec1.jmon"};
  }
  const std::string monitor = settings.get_string("monitor");
  if (monitor == "2") {
    return {Monitor::Mon2, "tec1.mon2"};
  }
  return {Monitor::Mon1, monitor == "1a" ? "tec1.mon1a" : monitor == "1b" ? "tec1.mon1b" : "tec1.mon1"};
}
int clock_of(const SettingsValues& settings) {
  constexpr int kKilohertz = 1000;
  return settings.get_string("model") == "tec1a" ? kJmonClockHz : std::stoi(settings.get_string("speed")) * kKilohertz;
}

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The TEC-1A's tapes are WAV or CSW recordings.");
}

class Tec1;

struct Link {
  Tec1* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

class Tec1 final : public BoardMachine {
  using Cpu = devices::Z80<Link>;
  friend Link;

public:
  explicit Tec1(const CoreCreateParams& params)
      : BoardMachine({"TEC-1", "tec1", clock_of(params.sync_settings), clock_of(params.sync_settings) / kFramesASecond,
                      kDigits, static_cast<int>(kDigits) + 1, kPictureWidth, kPictureHeight, kBoardGreen},
                     keyboard_rows(), {"hex", "txt", "bin"}, reader_of(model_of(params.sync_settings).monitor)),
        monitor_(model_of(params.sync_settings).monitor),
        ram_end_(monitor_ == Monitor::Jmon
                     ? kUtilities
                     : static_cast<std::uint16_t>(kRam + std::stoi(params.sync_settings.get_string("ram")) * 1024)),
        link_{this}, cpu_(link_), cassette_({}, read_cassette, clock_, clock_of(params.sync_settings)),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        reset_key_(keyboard_.key_index("Key RESET")), shift_key_(keyboard_.key_index("Key SHIFT")) {
    memory_.fill(0xFF);
    load_rom(params, model_of(params.sync_settings).firmware, 0);
    if (monitor_ == Monitor::Jmon) {
      load_rom(params, "tec1.utilities", kUtilities);
      cassette_.add_buttons(controller_);
    }
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    if (monitor_ == Monitor::Jmon) {
      cassette_.set_slot_number(bay_.attach(cassette_));
      offer<TapeDeckStatus>(cassette_);
      offer<DriveLight>(cassette_);
    }
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(display_domain_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_board_frame(input);
    if (monitor_ == Monitor::Jmon) {
      cassette_.sample(input);
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    encode_keys();
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      if (!stopped) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    lamp_.end_frame(clock_, frame_cycles_);
    const std::array<std::uint8_t, 1> lamps{lamp_.level(0, 0)};
    return end_board_frame(flags, lamps);
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("tec1", 1, [&] {
      archive.sync_array("ram", std::span(memory_).subspan(kRam, ram_end_ - kRam));
      cpu_.sync_state(archive);
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      lamp_.sync_state(archive, "lamp");
      archive.sync("digits_port", digits_port_);
      archive.sync("segments_port", segments_port_);
      archive.sync("key_code", key_code_);
      archive.sync("key_down", key_down_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  template <std::uint16_t kStart>
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    return program_or_bytes(image, kStart);
  }
  // Raw bytes go to where the monitor's users keep their programs.
  static ProgramReader reader_of(Monitor monitor) {
    if (monitor == Monitor::Mon1) {
      return &read_program<0x0800>;
    }
    return &read_program<0x0900>;
  }

  void load_rom(const CoreCreateParams& params, const std::string& id, std::uint16_t address) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error("The TEC-1 needs its monitor (" + id + "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), memory_.begin() + address);
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(memory_.begin() + kRam, memory_.begin() + ram_end_, std::uint8_t{0});
    key_code_ = 0;
    key_down_ = false;
    cpu_.SetNonMaskableInterrupt(false);
    restart_board();
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    digits_port_ = 0; // the two 8212s are cleared too
    segments_port_ = 0;
    update_outputs();
  }

  // The program's bytes, and its start as the monitor's current address, where GO runs it. MON-1 keeps that as a word
  // at 0FF7, MON-2 as four digits from 08D8, and JMON as a word at 082E.
  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    if (monitor_ == Monitor::Mon2) {
      constexpr std::uint16_t kAddressDigits = 0x08D8;
      for (int digit = 0; digit < 4; ++digit) {
        poke(static_cast<std::uint16_t>(kAddressDigits + digit),
             static_cast<std::uint8_t>((start >> (12 - 4 * digit)) & 0x0F));
      }
      return;
    }
    const std::uint16_t pointer = monitor_ == Monitor::Jmon ? 0x082E : 0x0FF7;
    poke(pointer, static_cast<std::uint8_t>(start & 0xFF));
    poke(static_cast<std::uint16_t>(pointer + 1), static_cast<std::uint8_t>(start >> 8));
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return memory_[address & kDecoded]; }
  void poke(std::uint16_t address, std::uint8_t value) {
    const std::uint16_t decoded = address & kDecoded;
    if (decoded >= kRam && decoded < ram_end_) {
      memory_[decoded] = value;
    }
  }

  // ---- the ports ----
  // The encoder latches the code of the key it finds first, and keeps it when the key is let go.
  void encode_keys() {
    constexpr int kColumns = 4;
    bool found = false;
    for (int row = 0; row < kKeyRows && !found; ++row) {
      for (int column = 0; column < kColumns && !found; ++column) {
        if (((keyboard_.line(static_cast<std::size_t>(column)) >> row) & 1) != 0) {
          found = true;
          if (!key_down_) {
            key_code_ = static_cast<std::uint8_t>(row * kColumns + column);
          }
        }
      }
    }
    key_down_ = found;
    cpu_.SetNonMaskableInterrupt(found);
  }

  std::uint8_t read_port(std::uint16_t port) {
    constexpr std::uint16_t kKeys = 0;
    constexpr std::uint16_t kInterface = 3;
    const std::uint16_t decoded = port & (monitor_ == Monitor::Jmon ? 0xFF : 0x07);
    if (decoded == kKeys) {
      polled_ = true;
      return static_cast<std::uint8_t>(0xC0 | key_code_ | (keyboard_.pressed(shift_key_) ? 0 : 0x20));
    }
    if (decoded == kInterface && monitor_ == Monitor::Jmon) {
      polled_ = true;
      const bool tape = cassette_.playing() && cassette_.ear();
      return static_cast<std::uint8_t>((key_down_ ? 0 : 0x40) | (tape ? 0x80 : 0) | 0x3F);
    }
    return 0xFF;
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    const std::uint16_t decoded = port & (monitor_ == Monitor::Jmon ? 0xFF : 0x07);
    if (decoded == 1) {
      digits_port_ = value;
    } else if (decoded == 2) {
      segments_port_ = value;
    } else {
      return;
    }
    update_outputs();
  }
  void update_outputs() {
    // The digits' lines run from the right: bit 0 is the last of the data, bit 2 the last of the address.
    constexpr std::array<std::uint8_t, kDigits> kDigitOf{5, 4, 3, 2, 1, 0};
    // Segments a to g and the point, as the port has them: a, f, g, b, point, c, e, d.
    constexpr std::array<std::uint8_t, 8> kSegmentOf{0, 5, 6, 1, 7, 2, 4, 3};
    std::uint32_t digits = 0;
    std::uint32_t segments = 0;
    for (std::size_t line = 0; line < kDigitOf.size(); ++line) {
      digits |= ((digits_port_ >> line) & 1u) << kDigitOf[line];
    }
    for (std::size_t line = 0; line < kSegmentOf.size(); ++line) {
      segments |= ((segments_port_ >> line) & 1u) << kSegmentOf[line];
    }
    digits_.show(clock_, digits, segments);
    const bool speaker = (digits_port_ & kSpeaker) != 0;
    speaker_.set_level(synth_, sound_time(), speaker);
    lamp_.show(clock_, 1, speaker ? 1 : 0);
    cassette_.output(speaker);
  }

  const Monitor monitor_;
  const std::uint16_t ram_end_;
  std::array<std::uint8_t, kDecoded + 1> memory_{};

  Link link_;
  Cpu cpu_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  boards::LightMeter lamp_{1, 2}; // the light across the loudspeaker
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(memory_).subspan(kRam, ram_end_ - kRam)};

  const std::size_t reset_key_;
  const std::size_t shift_key_;
  std::uint8_t digits_port_ = 0;
  std::uint8_t segments_port_ = 0;
  std::uint8_t key_code_ = 0;
  bool key_down_ = false;
  bool reset_key_held_ = false;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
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

class Tec1Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Talking Electronics ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "tec1",
        "",
        "TEC-1",
        "TEC-1",
        "Vitrine contributors",
        "The Z80 kit designed by the Australian magazine Talking Electronics to teach machine code.",
        "Talking Electronics",
        1983};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"tec1", "Zilog Z80, 1 MHz", "six 7-segment digits", "one-bit loudspeaker", "2K to 14K", "typed in"},
        {"tec1a", "Zilog Z80, 1.79 MHz", "six 7-segment digits", "one-bit loudspeaker", "12K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "tec1", {{"tec1", "TEC-1"}, {"tec1a", "TEC-1A with JMON"}});
      schema.add_enum("monitor", "Monitor", "The TEC-1's monitor ROM. The TEC-1A has JMON.", "1b",
                      {{"1", "MON-1"}, {"1a", "MON-1A"}, {"1b", "MON-1B"}, {"2", "MON-2"}});
      schema.add_enum("speed", "Clock", "The TEC-1's speed trimmer. The TEC-1A has a crystal.", "1000",
                      {{"250", "250 kHz"}, {"500", "500 kHz"}, {"1000", "1 MHz"}, {"2000", "2 MHz"}});
      schema.add_enum("ram", "Memory", "The TEC-1's 2K, with its spare socket filled, or with an expansion board.", "2",
                      {{"2", "2K"}, {"4", "4K"}, {"14", "14K"}});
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
        {"tec1.mon1b", "MON-1B", true, {{"2cec14a24fae769f22f6598b5a63fc79d90db394", kRomSize, "MON-1B"}}},
        {"tec1.mon1", "MON-1", false, {{"5c810885a3f0d03c54aea74aaaa8fae8a2fd9ad4", kRomSize, "MON-1"}}},
        {"tec1.mon1a", "MON-1A", false, {{"18aabc68d473206b7fc4e365c6b57a4e218482c3", kRomSize, "MON-1A"}}},
        {"tec1.mon2", "MON-2", false, {{"7659add30ca22b15a03d1cbac0892a5c25e47ecd", kRomSize, "MON-2"}}},
        {"tec1.jmon", "JMON (TEC-1A)", false, {{"701588ec5640d633d90d94b2ccd6f65422e19a70", kRomSize, "JMON"}}},
        {"tec1.utilities",
         "JMON's utilities (TEC-1A)",
         false,
         {{"dc5b3ade66bb11c54430056966ed99cdd299d82b", kRomSize, "JMON's utilities"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Tec1>(params); }
};

} // namespace

const emu::CoreFactory& tec1_factory() {
  static const Tec1Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
