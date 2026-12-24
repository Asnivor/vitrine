// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Synertek SYM-1 (1978, first sold as the VIM-1): a KIM-1 grown up, with a 4K monitor, three 6522s and a 6532, six
// digits, 28 keys, a beeper and two cassette formats, and sockets for BASIC and an editor-assembler.
//
//   0000-0FFF  RAM (1K as sold, 4K on the board, more on the expansion connector up to 7FFF)
//   8000-8FFF  the monitor, SUPERMON
//   A000-A00F  6522 1: tape input (PB6), the power-on signal (CA2), the recorder's motor (CB2)
//   A400-A41F  6532: keys, digits, beeper and tape output; its RAM at A600-A67F is the monitor's
//   A800-A80F  6522 2, the user's
//   AC00-AC0F  6522 3: its PA0 to PA3 write-protect the monitor's RAM and three blocks of 1K
//   B000-EFFF  the sockets: RAE-1 at B000 and E000, BASIC at C000 and D000
//   FF80-FFFF  the monitor's last page half until it takes CA2 low, then the 6532's RAM, where the vectors live
//
// Written from Synertek's SYM-1 Reference Manual and its schematic, with MAME's src/mame/synertek/sym1.cpp
// (GPL-2.0-or-later, Dirk Best and Robbbert) read beside them. No code was taken. See docs/sym1.md.

#include "cores/boards/sym1.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6502_debug.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6530/mos6530.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/kim_tape/kim_tape.h"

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

constexpr int kClockHz = 1'000'000;
constexpr int kFrameCycles = kClockHz / 60; // there is no video: a frame is what a television's would be

constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kSystemRam = 0x80;
constexpr std::uint16_t kRom = 0x8000;
constexpr std::uint16_t kRomEnd = 0x9000;
constexpr std::uint16_t kSockets = 0xB000;
constexpr std::uint16_t kSocketsEnd = 0xF000;
constexpr std::uint16_t kVectorPage = 0xFF80;
constexpr std::uint16_t kSystemRamAt = 0xA600;

// The monitor's variables, in the 6532's RAM.
constexpr std::uint16_t kProgramCounter = 0xA659;
constexpr std::uint16_t kUsualStart = 0x0200;

constexpr std::size_t kDigits = 6;
constexpr unsigned kBeeper = 6; // the 74145's outputs after the digits
constexpr unsigned kTapeOut = 7;
constexpr std::uint8_t kTapeIn = 0x40; // of the first 6522's port B

// ---- the keys ----

MatrixKey pad(const char* control, const char* label, const char* second, int line, int bit, const char* host,
              std::uint8_t look = MatrixKey::kPlain) {
  constexpr float kWidth = 1.2f;
  MatrixKey key;
  key.control = control;
  key.label = label;
  key.shifted = second;
  key.line = line;
  key.bit = bit;
  key.host = host;
  key.width = kWidth;
  key.look = look;
  return key;
}

std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{pad("Key LD 2", "LD 2", "LD 1", 0, 6, "L", kModifier), pad("Key SAV 2", "SAV 2", "SAV 1", 1, 6, "V", kModifier),
        pad("Key DEBUG ON", "DBG ON", "", -1, 0, "O", kModifier),
        pad("Key DEBUG OFF", "DBG OFF", "", -1, 0, "I", kModifier)},
       0.0f},
      {{pad("Key GO", "GO", "LD P", 0, 5, "G", kModifier), pad("Key REG", "REG", "SAV P", 1, 5, "R", kModifier),
        pad("Key MEM", "MEM", "WP", 2, 5, "M", kModifier), pad("Key RST", "RST", "", -1, 0, "T", kAccent)},
       0.0f},
      {{pad("Key CR", "CR", "S DBL", 0, 4, "Enter, Keypad Enter", kModifier),
        pad("Key -", "-", "+", 1, 4, "-, Keypad -, Up", kModifier),
        pad("Key >", "~", "BACK", 2, 4, "Right, Space, Left", kModifier),
        pad("Key SHIFT", "SHIFT", "", 3, 4, "Left Shift, Right Shift", kAccent | MatrixKey::kSticky)},
       0.0f},
      {{pad("Key C", "C", "CALC", 0, 3, "C"), pad("Key D", "D", "DEP", 1, 3, "D"), pad("Key E", "E", "EXEC", 2, 3, "E"),
        pad("Key F", "F", "FILL", 3, 3, "F")},
       0.0f},
      {{pad("Key 8", "8", "JUMP", 0, 2, "8, Keypad 8"), pad("Key 9", "9", "VER", 1, 2, "9, Keypad 9"),
        pad("Key A", "A", "ASCII", 2, 2, "A"), pad("Key B", "B", "B MOV", 3, 2, "B")},
       0.0f},
      {{pad("Key 4", "4", "USR 4", 0, 1, "4, Keypad 4"), pad("Key 5", "5", "USR 5", 1, 1, "5, Keypad 5"),
        pad("Key 6", "6", "USR 6", 2, 1, "6, Keypad 6"), pad("Key 7", "7", "USR 7", 3, 1, "7, Keypad 7")},
       0.0f},
      {{pad("Key 0", "0", "USR 0", 0, 0, "0, Keypad 0"), pad("Key 1", "1", "USR 1", 1, 0, "1, Keypad 1"),
        pad("Key 2", "2", "USR 2", 2, 0, "2, Keypad 2"), pad("Key 3", "3", "USR 3", 3, 0, "3, Keypad 3")},
       0.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 1100;
constexpr int kPictureHeight = 880;
constexpr Colour kBoardGreen{26, 88, 66};
constexpr Colour kTrack{38, 114, 86};
constexpr Colour kPrint{222, 228, 220};

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  for (int bundle = 0; bundle < 4; ++bundle) {
    const double y = 150 + bundle * 170;
    board.tracks({50, y}, {1040, y + 40}, 7, 9, kTrack);
  }
  // the edge connectors: application and expansion on the left, power and auxiliary at the top and the right
  for (const double top : {90.0, 500.0}) {
    for (int finger = 0; finger < 22; ++finger) {
      const double y = top + finger * 14;
      board.box(0, y, 32, 8.5, 1, {206, 170, 84});
      board.line({32, y + 4}, {70, y + 4}, 3, kTrack);
    }
  }
  for (int finger = 0; finger < 22; ++finger) {
    board.box(560 + finger * 14, 0, 8.5, 30, 1, {206, 170, 84});
  }
  for (const Point corner : {Point{52, 34}, {1066, 34}, {52, 846}, {1066, 846}}) {
    board.hole(corner, 14);
  }

  board.chip(100, 70, 300, 80, 20, "SYP6502");
  board.chip(100, 190, 300, 80, 20, "SYP6522 U25");
  board.chip(100, 310, 300, 80, 20, "SYP6522 U28");
  board.chip(100, 430, 300, 80, 20, "SYP6522 U29");
  board.chip(100, 550, 300, 80, 20, "SYP6532 U27");
  // the monitor and the three ROM sockets
  const std::array<const char*, 4> sockets{"SY2332 MON", "U21", "U22", "U23"};
  for (std::size_t socket = 0; socket < sockets.size(); ++socket) {
    board.chip(440, 70 + static_cast<double>(socket) * 92, 190, 66, 12, sockets[socket]);
  }
  // eight 2114s
  for (int chip = 0; chip < 8; ++chip) {
    board.chip(440 + (chip % 4) * 45, 460 + (chip / 4) * 130, 32, 108, 9, "");
  }
  board.chip(100, 680, 116, 38, 8, "74145");
  board.chip(250, 680, 116, 38, 7, "7406");
  board.chip(100, 750, 116, 38, 7, "74LS00");
  board.chip(250, 750, 90, 38, 4, "LM311");
  for (int row = 0; row < 6; ++row) {
    board.resistor(400, 740 + row * 17, 66);
    board.resistor(484, 740 + row * 17, 66);
  }
  board.capacitor({590, 760}, 18);
  board.capacitor({590, 810}, 18);
  board.disc({700, 120}, 44, {32, 32, 36}); // the beeper
  board.disc({700, 120}, 9, {8, 8, 10});
  board.text("SYM-1", {880, 80}, 30, kPrint);
  board.text("SYNERTEK SYSTEMS", {880, 112}, 11, kPrint);

  board.box(652, 178, 404, 104, 5, {18, 18, 20});
  board.shaded_box(660, 186, 388, 88, 3, {52, 10, 12}, {30, 5, 8});
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {702.0 + static_cast<double>(digit) * 61, 230};
    shape.height = 54;
    panel.add_digit(shape);
  }

  board.shaded_box(652, 306, 404, 536, 8, {44, 44, 48}, {28, 28, 32});
  boards::PadLook look;
  look.left = 668;
  look.top = 324;
  look.pitch_x = 95;
  look.pitch_y = 73;
  look.width = 86;
  look.height = 60;
  look.modifier = {{178, 196, 214}, {20, 24, 30}};
  look.accent = {{226, 176, 70}, {24, 22, 18}};
  add_pad(panel, keyboard_rows(), look);
}

// ---- the machine ----

class Sym1;

struct Link {
  Sym1* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  if (!devices::is_kim_tape(image)) {
    throw devices::TapeFormatError("The SYM-1 takes .kim tape files, and WAV or CSW recordings.");
  }
  return devices::read_kim_tape(image);
}

class Sym1 final : public BoardMachine {
  using Cpu = devices::M6502<Link>;
  friend Link;

public:
  explicit Sym1(const CoreCreateParams& params)
      : BoardMachine({"SYM-1", "sym1", kClockHz, kFrameCycles, kDigits, static_cast<int>(kDigits) + 2, kPictureWidth,
                      kPictureHeight, kBoardGreen},
                     keyboard_rows(), {"kim", "hex", "ptp", "txt", "bin", "prg"}, read_program),
        ram_(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024), link_{this},
        cpu_(link_, devices::M6502Variant::Nmos6502), cassette_({"kim"}, read_cassette, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        ram_domain_("RAM", std::span(ram_)), reset_key_(keyboard_.key_index("Key RST")),
        debug_on_key_(keyboard_.key_index("Key DEBUG ON")), debug_off_key_(keyboard_.key_index("Key DEBUG OFF")) {
    const std::string monitor = params.sync_settings.get_string("monitor") == "10" ? "sym1.mon10" : "sym1.mon11";
    load_rom(params, monitor, monitor_, true);
    sockets_.fill(0xFF);
    if (params.sync_settings.get_string("sockets") == "basic_rae") {
      // in address order; a missing one leaves its socket empty
      constexpr std::array<const char*, 4> kIds{"sym1.rae_b000", "sym1.bas_c000", "sym1.bas_d000", "sym1.rae_e000"};
      for (std::size_t socket = 0; socket < kIds.size(); ++socket) {
        load_rom(params, kIds[socket], std::span(sockets_).subspan(socket * kRomSize, kRomSize), false);
      }
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    finish_panel();
    cassette_.set_slot_number(bay_.attach(cassette_));
    attach_program_slot();

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(system_ram_domain_);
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
    if (keyboard_.pressed(debug_on_key_)) {
      single_step_ = true;
    } else if (keyboard_.pressed(debug_off_key_)) {
      single_step_ = false;
    }
    const bool reset = keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < kFrameCycles) {
      const bool tape = cassette_.playing() && cassette_.ear();
      set_tape_pin(tape);
      via1_.phi2_leading();
      via2_.phi2_leading();
      via3_.phi2_leading();
      riot_.tick();
      if (!stopped) {
        cpu_.set_irq(via1_.irq() || via2_.irq() || via3_.irq());
        debug_.tick();
        // DEBUG ON stops the CPU after each instruction that it fetches from outside the monitor.
        cpu_.set_nmi(single_step_ && cpu_.sync() && !in_monitor(cpu_.address()));
      }
      set_tape_pin(tape);
      via1_.phi2_trailing();
      via2_.phi2_trailing();
      via3_.phi2_trailing();
      power_on_signal_ = via1_.a.c2 != 0;
      cassette_.motor(via1_.b.c2 != 0);
      advance_clock(1);
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("sym1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("system_ram", std::span(system_ram_));
      cpu_.sync_state(archive);
      archive.section("via1", 1, [&] { via1_.sync_state(archive); });
      archive.section("via2", 1, [&] { via2_.sync_state(archive); });
      archive.section("via3", 1, [&] { via3_.sync_state(archive); });
      riot_.sync_state(archive, "6532");
      cassette_.sync_state(archive);
      beeper_.sync_state(archive);
      archive.sync("power_on_signal", power_on_signal_);
      archive.sync("single_step", single_step_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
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

  static void load_rom(const CoreCreateParams& params, const std::string& id, std::span<std::uint8_t> to,
                       bool required) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (rom && rom->size() == to.size()) {
      std::copy(rom->begin(), rom->end(), to.begin());
    } else if (required) {
      throw std::runtime_error("The SYM-1 needs its monitor (" + id + "): see the firmware manager.");
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    system_ram_.fill(0);
    single_step_ = false;
    cpu_.power_on();
    restart_board();
    reset_line();
  }
  void reset_line() override {
    via1_.reset();
    via2_.reset();
    via3_.reset();
    riot_.reset();
    power_on_signal_ = true; // CA2 floats high: the monitor's own page is at the vectors
    cpu_.reset_now();
    update_outputs();
  }

  // The program's bytes, and its start in the PC that the monitor keeps: GO CR runs it.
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
  static bool in_monitor(std::uint16_t address) { return address >= kRom && address < kRomEnd; }
  static bool in_system_ram(std::uint16_t address) {
    return address >= kSystemRamAt && address < kSystemRamAt + kSystemRam;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (in_monitor(address)) {
      return monitor_[address - kRom];
    }
    if (address >= kVectorPage) {
      const std::size_t offset = address - kVectorPage;
      return power_on_signal_ ? monitor_[kRomSize - kSystemRam + offset] : system_ram_[offset];
    }
    if (address >= kSockets && address < kSocketsEnd) {
      return sockets_[address - kSockets];
    }
    if (in_system_ram(address)) {
      return system_ram_[address - kSystemRamAt];
    }
    switch (address & 0xFC00) {
    case 0xA000:
      return via1_.peek(address & 0x0F);
    case 0xA400:
      return riot_.peek(static_cast<std::uint8_t>(address & 0x1F));
    case 0xA800:
      return via2_.peek(address & 0x0F);
    case 0xAC00:
      return via3_.peek(address & 0x0F);
    default:
      return 0xFF;
    }
  }
  // As a tool or a program file writes: whatever the write protection says.
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (in_system_ram(address)) {
      system_ram_[address - kSystemRamAt] = value;
    }
  }

  // The third 6522's PA0 takes the write line away from the 6532's RAM when it is low, and PA1 to PA3 from the second,
  // third and fourth K. (The jumpers for all four are in place.)
  [[nodiscard]] bool writable(std::uint16_t address) const {
    constexpr unsigned kProtectedBlocks = 4;
    const unsigned block = in_system_ram(address) || address >= kVectorPage ? 0 : address / 1024u;
    if (address < 1024 || block >= kProtectedBlocks) {
      return true;
    }
    return ((via3_.a.p >> block) & 1) != 0;
  }

  std::uint8_t read_memory(std::uint16_t address) {
    debug_.ram_access(address, false);
    if (address < ram_.size() || address >= kSockets || in_monitor(address) || in_system_ram(address)) {
      return peek(address);
    }
    switch (address & 0xFC00) {
    case 0xA000:
      return via1_.read(address & 0x0F);
    case 0xA400:
      update_keys();
      return riot_.read(static_cast<std::uint8_t>(address & 0x1F));
    case 0xA800:
      return via2_.read(address & 0x0F);
    case 0xAC00:
      return via3_.read(address & 0x0F);
    default:
      return 0xFF;
    }
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    debug_.ram_access(address, true);
    if (address < ram_.size()) {
      if (writable(address)) {
        ram_[address] = value;
      }
      return;
    }
    if (in_system_ram(address) || address >= kVectorPage) {
      if (writable(address)) {
        system_ram_[address & (kSystemRam - 1)] = value;
      }
      return;
    }
    switch (address & 0xFC00) {
    case 0xA000:
      via1_.write(address & 0x0F, value);
      break;
    case 0xA400:
      riot_.write(static_cast<std::uint8_t>(address & 0x1F), value);
      update_outputs();
      break;
    case 0xA800:
      via2_.write(address & 0x0F, value);
      break;
    case 0xAC00:
      via3_.write(address & 0x0F, value);
      break;
    default:
      return;
    }
    debug_.port_write(address, value);
  }

  // ---- the ports ----
  void set_tape_pin(bool level) {
    if (!level) {
      via1_.b.p &= static_cast<std::uint8_t>(~kTapeIn);
    }
  }

  // The keys join seven lines of port A with four others: PA7 and PB0 to PB2. The monitor drives either side low and
  // reads the other, first to find a key's row and then its column.
  void update_keys() {
    constexpr std::size_t kRows = 4;
    const auto low_a = static_cast<std::uint8_t>(~riot_.port_a());
    const auto low_b = static_cast<std::uint8_t>(~riot_.port_b());
    const unsigned rows_low = (low_a >> 7) | ((low_b & 7u) << 1);
    unsigned columns = 0;
    unsigned rows = 0;
    for (std::size_t row = 0; row < kRows; ++row) {
      const std::uint32_t pressed = keyboard_.line(row);
      if (((rows_low >> row) & 1) != 0) {
        columns |= pressed;
      }
      if ((pressed & low_a & 0x7F) != 0) {
        rows |= 1u << row;
      }
    }
    if (riot_.direction_a() != 0xFF) {
      polled_ = true;
    }
    riot_.set_port_a(static_cast<std::uint8_t>(~((columns & 0x7F) | ((rows & 1) << 7))));
    // PB6 is the teleprinter's line at rest, PB7 the terminal's (which rests low there, behind its receiver)
    constexpr unsigned kTerminal = 0x80;
    riot_.set_port_b(static_cast<std::uint8_t>(~((rows >> 1) | kTerminal)));
  }
  void update_outputs() {
    const unsigned selected = riot_.port_b() & 0x0F;
    digits_.show(clock_, selected < kDigits ? 1u << selected : 0, riot_.port_a());
    beeper_.set_level(synth_, sound_time(), selected == kBeeper);
    cassette_.output(selected == kTapeOut);
  }

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kSystemRam> system_ram_{};
  std::array<std::uint8_t, kRomSize> monitor_{};
  std::array<std::uint8_t, 4 * kRomSize> sockets_{};

  Link link_;
  Cpu cpu_;
  devices::Via6522 via1_;
  devices::Via6522 via2_;
  devices::Via6522 via3_;
  devices::Mos6530 riot_{devices::Mos6530::Part::Riot6532};
  Cassette cassette_;
  devices::OneBitBeeper beeper_{"beeper"};
  M6502Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain system_ram_domain_{"6532 RAM", std::span(system_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(monitor_), false};

  const std::size_t reset_key_;
  const std::size_t debug_on_key_;
  const std::size_t debug_off_key_;
  bool power_on_signal_ = true;
  bool single_step_ = false;
  bool reset_key_held_ = false;
};

std::uint8_t Link::read(std::uint16_t address) { return machine_->read_memory(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { machine_->write_memory(address, value); }

class Sym1Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Synertek ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"sym1",
                                "",
                                "SYM-1",
                                "SYM-1",
                                "Vitrine contributors",
                                "Synertek's answer to the KIM-1: the same idea with a bigger monitor, more ports and "
                                "room for BASIC.",
                                "Synertek",
                                1978};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "MOS 6502, 1 MHz", "six 7-segment digits", "beeper", "1K to 32K", "cassette, three 6522s, 6532"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "sym1", {{"sym1", "SYM-1"}});
      schema.add_enum("ram", "Memory", "1K as sold, up to 4K in the board's sockets, 32K with an expansion board.", "4",
                      {{"1", "1K"}, {"2", "2K"}, {"4", "4K"}, {"32", "32K"}});
      schema.add_enum("monitor", "Monitor", "SUPERMON's version.", "11", {{"11", "1.1"}, {"10", "1.0"}});
      schema.add_enum("sockets", "ROM sockets",
                      "BASIC (JUMP to C000) and the RAE-1 editor and assembler (B000), if their files are there. Both "
                      "talk to a terminal, not to the keypad.",
                      "empty", {{"empty", "Empty"}, {"basic_rae", "BASIC and RAE-1"}});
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
        {"sym1.mon11", "SUPERMON 1.1", true, {{"cebdf815105592658cfb7af262f2101d2aeab786", kRomSize, "SUPERMON 1.1"}}},
        {"sym1.mon10", "SUPERMON 1.0", false, {{"6ac52c54adb7a086d51bc7f6d55dd30ab3a0a331", kRomSize, "SUPERMON 1.0"}}},
        {"sym1.bas_c000",
         "BASIC, C000",
         false,
         {{"7447a5e229140cbbde4cf90886966a5d93aa24e1", kRomSize, "BASIC, C000"}}},
        {"sym1.bas_d000",
         "BASIC, D000",
         false,
         {{"240301bf8bb8ddb99b65a585f17895e1ad872631", kRomSize, "BASIC, D000"}}},
        {"sym1.rae_b000",
         "RAE-1, B000",
         false,
         {{"6f2f10649b54f54217bb35c8c453b5d05434bd86", kRomSize, "RAE-1, B000"}}},
        {"sym1.rae_e000",
         "RAE-1, E000",
         false,
         {{"c7dd812962c2e2edd2faa7055e9cce4e769c0388", kRomSize, "RAE-1, E000"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Sym1>(params); }
};

} // namespace

const emu::CoreFactory& sym1_factory() {
  static const Sym1Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
