// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/trainer/mk14.cpp (BSD-3-Clause, Miodrag Milanovic and Robbbert), for the address map,
// the keys' wiring and the video board
// Modifications: written anew as a machine of Vitrine's

// The MK14 (1977), Science of Cambridge's kit and Clive Sinclair's first computer: National's SC/MP II, 512 bytes of
// monitor, a pocket calculator's display and twenty keys, for £39.95.
//
//   000-1FF  the monitor, SCIOS; there again up to 7FF unless expansion RAM is fitted at 200-7FF
//   800-87F  the INS8154's ports, an option; its 128 bytes of RAM are at 880-8FF
//   900-9FF  the digits (written) and the keys (read), one of eight by the address
//   B00-BFF  RAM, an option
//   F00-FFF  RAM; the monitor has its variables at the ends
//
// Only twelve address lines are used. Flag 0 is the tape's output, and what people put a loudspeaker on; the tape's
// input is SIN and sense B.
//
// The VDU is another board of Science of Cambridge's, 16 by 16 characters or 64 by 64 dots for a television, from two
// 256-byte pages of the MK14's own memory.
//
// See docs/mk14.md.

#include "cores/boards/mk14.h"

#include "cores/boards/board_machine.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/scmp_debug.h"
#include "devices/cpu/scmp/scmp.h"
#include "devices/io/ins8154/ins8154.h"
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

// The machine is counted in microcycles, of four periods of the crystal.
constexpr int kFramesASecond = 50;
constexpr int kClockHz = 4'433'619 / 4;
constexpr int kVduClockHz = 4'000'000 / 4; // the video board brings its own crystal

constexpr std::size_t kRomSize = 0x200;
constexpr std::uint16_t kDecoded = 0x0FFF;
constexpr std::uint16_t kExpansion = 0x200;
constexpr std::uint16_t kExpansionEnd = 0x800;
constexpr std::uint16_t kPorts = 0x800; // and the INS8154's RAM in its upper half
constexpr std::uint16_t kKeysAndDigits = 0x900;
constexpr std::uint16_t kExtraRam = 0xB00;
constexpr std::uint16_t kRam = 0xF00;
constexpr std::uint16_t kUsualStart = 0xF20;

// The monitor's variables: the address on the display, which GO starts at.
constexpr std::uint16_t kAddressLow = 0xF0C;
constexpr std::uint16_t kAddressHigh = 0xF0E;

constexpr std::size_t kDigits = 8;
constexpr std::uint8_t kFlag0 = 0x01;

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
  return {
      {{key("Key GO", "Go", 2, 5, "G"), key("Key MEM", "Mem", 3, 5, "M, Space"),
        key("Key ABORT", "Abort", 4, 5, "Left, Keypad -"), key("Key A", "a", 0, 4, "A")},
       0.0f},
      {{key("Key 7", "7", 7, 7, "7, Keypad 7"), key("Key 8", "8", 0, 6, "8, Keypad 8"),
        key("Key 9", "9", 1, 6, "9, Keypad 9"), key("Key B", "b", 1, 4, "B")},
       0.0f},
      {{key("Key 4", "4", 4, 7, "4, Keypad 4"), key("Key 5", "5", 5, 7, "5, Keypad 5"),
        key("Key 6", "6", 6, 7, "6, Keypad 6"), key("Key C", "c", 2, 4, "C")},
       0.0f},
      {{key("Key 1", "1", 1, 7, "1, Keypad 1"), key("Key 2", "2", 2, 7, "2, Keypad 2"),
        key("Key 3", "3", 3, 7, "3, Keypad 3"), key("Key D", "d", 3, 4, "D")},
       0.0f},
      {{key("Key TERM", "Term", 7, 5, "Return, Keypad Enter"), key("Key 0", "0", 0, 7, "0, Keypad 0"),
        key("Key F", "f", 7, 4, "F"), key("Key E", "e", 6, 4, "E")},
       0.0f},
      {{key("Key RESET", "Reset", -1, 0, "Backspace", MatrixKey::kAccent)}, 3.0f},
  };
}

// ---- the board ----

constexpr int kPictureWidth = 640;
constexpr int kPictureHeight = 1000;
constexpr Colour kBoardGreen{142, 158, 138};
constexpr Colour kTrack{186, 194, 180};
constexpr Colour kPrint{30, 34, 30};

// The television beside the board, when there is a VDU.
constexpr int kScreenDots = 128;
constexpr int kScreenLines = 256;
constexpr int kScreenLeft = kPictureWidth + 44;
constexpr int kScreenTop = 244;
constexpr int kDotWidth = 4;
constexpr int kLineHeight = 2;
constexpr int kWidthWithScreen = kScreenLeft + kScreenDots * kDotWidth + 44;

void draw_television(BoardPanel& panel) {
  Drawing& board = panel.board();
  constexpr double kWidth = kScreenDots * kDotWidth;
  constexpr double kHeight = kScreenLines * kLineHeight;
  board.box(kPictureWidth, 0, kWidthWithScreen - kPictureWidth, kPictureHeight, 0, {58, 50, 44});
  board.shaded_box(kScreenLeft - 34, kScreenTop - 44, kWidth + 68, kHeight + 130, 26, {206, 202, 192}, {158, 152, 142});
  board.box(kScreenLeft - 16, kScreenTop - 16, kWidth + 32, kHeight + 32, 18, {14, 14, 16});
  for (int knob = 0; knob < 3; ++knob) {
    const Point centre{kScreenLeft + 40.0 + knob * 54, kScreenTop + kHeight + 52};
    board.disc(centre, 16, {52, 50, 48});
    board.disc(centre, 11, {92, 90, 86});
  }
  board.text("MK14 VDU", {kScreenLeft + kWidth - 70, kScreenTop + kHeight + 52}, 17, {66, 62, 58});
  BoardPanel::Raster picture;
  picture.x = kScreenLeft;
  picture.y = kScreenTop;
  picture.columns = kScreenDots;
  picture.rows = kScreenLines;
  picture.scale_x = kDotWidth;
  picture.scale_y = kLineHeight;
  picture.ink = {226, 232, 240};
  picture.paper = {16, 17, 20};
  panel.add_raster(picture);
}

void draw_board(BoardPanel& panel) {
  Drawing& board = panel.board();
  board.tracks({40, 20}, {470, 60}, 12, 8, kTrack);
  board.tracks({130, 300}, {420, 330}, 9, 8, kTrack);
  for (int line = 0; line < 22; ++line) { // the edge connector's lines, down the right and along the bottom
    board.line({474.0 + line * 6, 640}, {474.0 + line * 6, 996}, 2, kTrack);
    board.line({40.0 + line * 19, 0}, {40.0 + line * 19, 22}, 9, kTrack);
  }
  board.chip(92, 116, 268, 74, 20, "INS8154N");
  board.chip(120, 356, 290, 74, 20, "INS8060N");
  board.chip(36, 210, 110, 34, 9, "2111");
  board.chip(36, 282, 110, 34, 9, "2111");
  for (int chip = 0; chip < 6; ++chip) {
    constexpr std::array<const char*, 6> kNames{"74S571", "74S571", "74LS00", "2111", "2111", "74LS157"};
    board.chip(464, 44 + chip * 72, 122, 36, 8, kNames[static_cast<std::size_t>(chip)]);
  }
  board.chip(118, 476, 118, 34, 7, "74LS173");
  board.chip(262, 476, 126, 34, 7, "74LS173");
  board.chip(464, 486, 134, 36, 8, "DM7445N");
  board.chip(464, 562, 134, 36, 8, "80L95");
  board.shaded_box(30, 366, 70, 62, 8, {196, 198, 200}, {134, 138, 142}); // the crystal
  board.text("4.4336", {65, 397}, 10, {66, 68, 72});
  for (int row = 0; row < 6; ++row) {
    board.resistor(36, 462 + row * 20, 58);
  }
  board.shaded_box(536, 700, 22, 62, 7, {72, 108, 210}, {34, 58, 140});

  // the calculator's display: small digits, each under a lens
  board.box(104, 540, 346, 64, 4, {206, 216, 206});
  board.shaded_box(112, 546, 330, 52, 6, {76, 26, 22}, {38, 13, 12});
  constexpr double kPitch = 36;
  for (std::size_t place = 0; place <= kDigits; ++place) { // nine lenses, the first with nothing wired to it
    board.disc({132 + static_cast<double>(place) * kPitch, 572}, 16, {98, 36, 30});
  }
  for (std::size_t digit = 0; digit < kDigits; ++digit) {
    BoardPanel::Digit shape;
    shape.centre = {132 + static_cast<double>(digit + 1) * kPitch, 572};
    shape.height = 24;
    shape.colour = {255, 62, 40};
    panel.add_digit(shape);
  }

  // the black keypad under its plate, and the reset button that people added beside it
  board.shaded_box(24, 628, 428, 356, 6, {30, 30, 32}, {16, 16, 18});
  for (const Point corner : {Point{44, 650}, Point{432, 650}, Point{432, 962}}) {
    board.disc(corner, 13, {222, 222, 210});
  }
  board.box(136, 630, 204, 22, 0, {236, 236, 228});
  board.text("Science of Cambridge", {238, 641}, 14, kPrint);
  board.box(136, 960, 204, 22, 0, {236, 236, 228});
  board.text("Mk 14", {238, 971}, 17, kPrint);
  boards::PadLook look;
  look.left = 52;
  look.top = 664;
  look.pitch_x = 98;
  look.pitch_y = 58;
  look.width = 78;
  look.height = 48;
  look.plain = {{238, 238, 230}, {28, 28, 30}};
  auto rows = keyboard_rows();
  const MatrixKey reset = rows.back().keys.front();
  rows.pop_back();
  add_pad(panel, rows, look);
  BoardPanel::Key button;
  button.control = reset.control;
  button.x = 510;
  button.y = 810;
  button.width = 62;
  button.height = 62;
  button.cap = {214, 40, 40};
  button.ink = {255, 240, 236};
  button.label = reset.label;
  panel.add_key(button);
}

// ---- the machine ----

bool has_vdu(const SettingsValues& settings) { return settings.get_bool("vdu"); }
int clock_of(const SettingsValues& settings) { return has_vdu(settings) ? kVduClockHz : kClockHz; }

std::vector<devices::TapeBlock> read_cassette(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The MK14's tapes are WAV or CSW recordings.");
}

class Mk14;

struct Link {
  Mk14* machine_;
  void instruction_start(std::uint16_t address, bool interrupt);
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  bool sense_a() { return false; }
  bool sense_b();
  void flags_changed(std::uint8_t flags);
  bool serial_in();
  void serial_out(bool /*level*/) {}
  void halt_pulse() {}
};

class Mk14 final : public BoardMachine {
  using Cpu = devices::Scmp<Link>;
  friend Link;

public:
  explicit Mk14(const CoreCreateParams& params)
      : BoardMachine({"MK14", "mk14", clock_of(params.sync_settings), clock_of(params.sync_settings) / kFramesASecond,
                      kDigits, static_cast<int>(kDigits) + 1,
                      has_vdu(params.sync_settings) ? kWidthWithScreen : kPictureWidth, kPictureHeight, kBoardGreen},
                     keyboard_rows(), {"hex", "txt", "bin"}, read_program),
        vdu_(has_vdu(params.sync_settings)), options_(params.sync_settings.get_string("ram") != "256"),
        expansion_(params.sync_settings.get_string("ram") == "2176"), link_{this}, cpu_(link_),
        cassette_({}, read_cassette, clock_, clock_of(params.sync_settings)),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }),
        reset_key_(keyboard_.key_index("Key RESET")) {
    const char* monitor = params.sync_settings.get_string("monitor") == "1" ? "mk14.scios1" : "mk14.scios2";
    load_rom(params, monitor, rom_);
    if (vdu_) {
      load_rom(params, "mk14.characters", characters_);
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    draw_board(panel_);
    if (vdu_) {
      draw_television(panel_);
    }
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
    const bool stopped = reset || reset_held_;
    while (frame_cycle_ < frame_cycles_) {
      if (stopped) {
        advance_clock(frame_cycles_ - frame_cycle_);
        continue;
      }
      if (busy_ == 0) {
        busy_ = cpu_.step();
      }
      // A DLY can take several frames.
      const int cycles = std::min(busy_, frame_cycles_ - frame_cycle_);
      advance_clock(cycles);
      busy_ -= cycles;
    }
    return end_board_frame(flags);
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    page_ = std::stoi(settings.get_string("vdu_page"), nullptr, 16) << 8;
    second_page_ = std::stoi(settings.get_string("vdu_second_page"), nullptr, 16) << 8;
    const std::string mode = settings.get_string("vdu_mode");
    graphics_ = {mode == "graphics", mode == "graphics" || mode == "mixed"};
    inverse_ = settings.get_bool("vdu_inverse");
  }

  void sync_state(StateArchive& archive) override {
    sync_board(archive);
    archive.section("mk14", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      archive.section("ins8154", 1, [&] { ports_.sync_state(archive); });
      cassette_.sync_state(archive);
      speaker_.sync_state(archive);
      archive.sync("busy", busy_);
      archive.sync("reset_key_held", reset_key_held_);
    });
  }

private:
  // Raw bytes go to where they fit: the board's RAM has no more than 224 bytes from where programs usually start.
  static Program read_program(std::span<const std::uint8_t> image, std::string_view /*name*/) {
    constexpr std::size_t kMostAtUsualStart = 0x1000 - kUsualStart;
    constexpr std::uint16_t kExpansionStart = 0x400;
    return program_or_bytes(image, image.size() <= kMostAtUsualStart ? kUsualStart : kExpansionStart);
  }

  static void load_rom(const CoreCreateParams& params, const char* id, std::span<std::uint8_t> to) {
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != to.size()) {
      throw std::runtime_error(std::string("The MK14 needs its ROM (") + id + "): see the firmware manager.");
    }
    std::copy(rom->begin(), rom->end(), to.begin());
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    ports_.fill_ram(0);
    restart_board();
    reset_line();
  }
  void reset_line() override {
    ports_.reset();
    cpu_.reset();
    busy_ = 0;
    digits_.show(clock_, 0, 0);
  }

  void put_program(const Program& program) override {
    for (const auto& block : program.blocks) {
      for (std::size_t index = 0; index < block.data.size(); ++index) {
        poke(static_cast<std::uint16_t>(block.address + index), block.data[index]);
      }
    }
    const std::uint16_t start = program.start.value_or(program.blocks.front().address);
    poke(kAddressLow, static_cast<std::uint8_t>(start & 0xFF));
    poke(kAddressHigh, static_cast<std::uint8_t>(start >> 8));
  }

  // ---- memory ----
  [[nodiscard]] bool in_ram(std::uint16_t address) const {
    return (address & 0xF00) == kRam || (options_ && (address & 0xF00) == kExtraRam) ||
           (expansion_ && address >= kExpansion && address < kExpansionEnd);
  }
  [[nodiscard]] static bool in_ports(std::uint16_t address) { return (address & 0x900) == kPorts; }
  [[nodiscard]] static bool in_keys(std::uint16_t address) { return (address & 0xB00) == kKeysAndDigits; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t full) const {
    const std::uint16_t address = full & kDecoded;
    if (in_ram(address)) {
      return ram_[address];
    }
    if (address < kExpansionEnd) {
      return rom_[address & (kRomSize - 1)];
    }
    if (in_ports(address) && options_) {
      return (address & 0x80) != 0 ? ports_.read_ram(address) : ports_.read(address & 0x7F);
    }
    return in_keys(address) ? read_keys(address) : 0xFF;
  }
  void poke(std::uint16_t full, std::uint8_t value) {
    const std::uint16_t address = full & kDecoded;
    if (in_ram(address)) {
      ram_[address] = value;
    } else if (in_ports(address) && options_ && (address & 0x80) != 0) {
      ports_.write_ram(address, value);
    }
  }
  std::uint8_t read(std::uint16_t address) {
    polled_ = polled_ || in_keys(address & kDecoded);
    return peek(address);
  }
  void write(std::uint16_t full, std::uint8_t value) {
    const std::uint16_t address = full & kDecoded;
    if (in_keys(address)) {
      const unsigned digit = address & 0xFF;
      digits_.show(clock_, digit < kDigits ? 1u << (kDigits - 1 - digit) : 0, value);
    } else if (in_ports(address) && options_ && (address & 0x80) == 0) {
      ports_.write(address & 0x7F, value);
    } else {
      poke(address, value);
    }
  }
  [[nodiscard]] std::uint8_t read_keys(std::uint16_t address) const {
    const std::size_t digit = address & 0xFF;
    return digit < kDigits ? static_cast<std::uint8_t>(~keyboard_.line(digit)) : std::uint8_t{0xFF};
  }

  // ---- the tape and the loudspeaker ----
  bool tape_level() { return cassette_.playing() && cassette_.ear(); }
  void set_flags(std::uint8_t flags) {
    const bool level = (flags & kFlag0) != 0;
    speaker_.set_level(synth_, sound_time(), level);
    cassette_.output(level);
  }

  // ---- the VDU ----
  void draw_rasters(BoardPanel& panel) override {
    if (!vdu_) {
      return;
    }
    constexpr std::size_t kHalf = kScreenDotsBytes * kScreenLines / 2;
    draw_page(page_, graphics_[0], std::span(screen_).first(kHalf));
    draw_page(page_ | second_page_, graphics_[1], std::span(screen_).last(kHalf));
    panel.draw_raster(0, screen_);
  }
  void draw_page(int address, bool graphics, std::span<std::uint8_t> to) const {
    const unsigned inverse = inverse_ ? 0xFF : 0;
    for (std::size_t line = 0; line < kScreenLines / 2; ++line) {
      for (std::size_t column = 0; column < kScreenDotsBytes; ++column) {
        unsigned dots = 0;
        if (graphics) { // eight bytes to a line, each dot two wide and four lines high
          const std::uint8_t value = peek(static_cast<std::uint16_t>(address + (line / 4) * 8 + column / 2));
          const unsigned half = column % 2 == 0 ? value >> 4 : value & 0x0Fu;
          for (unsigned bit = 0; bit < 4; ++bit) {
            dots |= ((half >> bit) & 1) * (3u << (2 * bit));
          }
        } else {
          const std::uint8_t code = peek(static_cast<std::uint16_t>(address + (line / 8) * 16 + column));
          dots = static_cast<unsigned>(characters_[(code & 0x3Fu) * 8 + line % 8]) << 1;
          dots ^= (code & 0x80) != 0 ? 0xFFu : 0u;
        }
        to[line * kScreenDotsBytes + column] = static_cast<std::uint8_t>(dots ^ inverse);
      }
    }
  }

  static constexpr std::size_t kScreenDotsBytes = kScreenDots / 8;

  const bool vdu_;
  const bool options_;   // the INS8154 and the second 256 bytes
  const bool expansion_; // RAM at 200-7FF
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 0x200> characters_{};
  std::array<std::uint8_t, kDecoded + 1> ram_{}; // by address

  Link link_;
  Cpu cpu_;
  devices::Ins8154 ports_;
  Cassette cassette_;
  devices::OneBitBeeper speaker_{"speaker"};
  ScmpDebug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_).subspan(kRam, 0x100)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};

  // the VDU's links
  int page_ = 0;
  int second_page_ = 0;
  std::array<bool, 2> graphics_{};
  bool inverse_ = false;
  std::array<std::uint8_t, kScreenDotsBytes * kScreenLines> screen_{};

  const std::size_t reset_key_;
  int busy_ = 0; // microcycles left of the instruction
  bool reset_key_held_ = false;
};

void Link::instruction_start(std::uint16_t address, bool interrupt) {
  machine_->debug_.instruction(address, interrupt);
}
std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
bool Link::sense_b() { return machine_->tape_level(); }
void Link::flags_changed(std::uint8_t flags) { machine_->set_flags(flags); }
bool Link::serial_in() { return machine_->tape_level(); }

std::vector<SettingOption> page_options() {
  static constexpr char kDigitsOfHex[] = "0123456789ABCDEF";
  std::vector<SettingOption> options;
  for (std::size_t page = 0; page < 16; ++page) {
    const std::string digit(1, kDigitsOfHex[page]);
    options.push_back({digit, digit + "00"});
  }
  return options;
}

class Mk14Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "Science of Cambridge ");
    list.push_back({"mk14-vdu",
                    "MK14 with the VDU",
                    "The video board and all the memory.",
                    {{"model", std::string("mk14")}, {"ram", std::string("2176")}, {"vdu", true}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"mk14",
                                "",
                                "MK14",
                                "MK14",
                                "Vitrine contributors",
                                "A kit from Clive Sinclair's Science of Cambridge that cost £39.95, with a hexadecimal "
                                "keypad and a row of digits.",
                                "Science of Cambridge",
                                1977};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "National SC/MP II (INS8060), 1.11 MHz", "eight 7-segment digits; VDU: 16x16 characters, 64x64 dots",
         "one-bit loudspeaker", "256 bytes to 2K", "cassette, INS8154"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "mk14", {{"mk14", "MK14"}});
      schema.add_enum("ram", "Memory",
                      "The kit had 256 bytes. The full board has 256 more and the RAM I/O chip; expansion RAM fills "
                      "0200 to 07FF.",
                      "640",
                      {{"256", "256 bytes"}, {"640", "640 bytes, full board"}, {"2176", "2K, with expansion RAM"}});
      schema.add_enum("monitor", "Monitor", "", "2", {{"2", "SCIOS V2"}, {"1", "SCIOS V1"}});
      schema.add_bool("vdu", "VDU", "The video board, with a television beside the MK14.", false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "", 50, 0, 100);
      schema.add_enum("vdu_page", "VDU page", "The memory that the upper half of the screen shows.", "2",
                      page_options());
      schema.add_enum("vdu_second_page", "VDU second page", "Added to the page's address for the lower half.", "1",
                      {{"0", "The same page"}, {"1", "100"}, {"2", "200"}, {"4", "400"}, {"8", "800"}});
      schema.add_enum("vdu_mode", "VDU mode", "", "characters",
                      {{"characters", "Characters"}, {"graphics", "Graphics"}, {"mixed", "Characters above graphics"}});
      schema.add_bool("vdu_inverse", "VDU inverse video", "", false);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"mk14.scios2", "SCIOS V2 monitor", true, {{"802dc637ce5391a2a6627f76f919b12a869b56ef", kRomSize, "V2"}}},
        {"mk14.scios1", "SCIOS V1 monitor", false, {{"795829a2025e24d87a413e245d72a284f872e0db", kRomSize, "V1"}}},
        {"mk14.characters",
         "The VDU's character generator (DM8678CAB)",
         false,
         {{"30d2dd9658823cdc2b2f6ef37f5a05d6f3e0db76", 0x200, "DM8678CAB"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Mk14>(params); }
};

} // namespace

const emu::CoreFactory& mk14_factory() {
  static const Mk14Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
