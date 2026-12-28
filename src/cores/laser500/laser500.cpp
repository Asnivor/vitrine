// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/vtech/vtech2.cpp, vtech2_m.cpp and vtech2_v.cpp (GPL-2.0-or-later, copyright-holder
// Juergen Buchmueller)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// VTech's Laser 350, 500 and 700: a Z80 with BASIC in 32K of ROM, 640 x 192 and sixteen colours out of the main
// memory, a speaker, and a disk interface like the Apple II's.
//
// The address space is four windows of 16K, and ports &40 to &43 say which of sixteen banks is in each:
//
//    0,  1   the ROM
//    2       the keyboard, the tape, the speaker and the picture's mode, in its last 6K
//    3       the RAM of the Laser 350
//    4 to 7  the RAM of the 500, the picture's in the last
//    8 to 11 the rest of the 700's
//   12 to 15 a cartridge's ROM
//
// From MAME's driver (the banks, the ports, the colours and the picture's layout), the owners' documents and the
// machine's ROM. See docs/laser500.md.

#include "cores/laser500/laser500.h"

#include "cores/laser500/disk_unit.h"
#include "cores/laser500/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"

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

// 14.77873 MHz is the picture's dot clock, four dots a T-state.
constexpr int kClockHz = 3'694'682;
constexpr int kLineCycles = 236;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLines * kLineCycles;
constexpr int kInterruptCycles = 64;

// The picture, in dots and lines.
constexpr int kTextWidth = 640;
constexpr int kTextHeight = 192;
constexpr int kSideBorder = 32;
constexpr int kEndBorder = 16;
constexpr int kWidth = kTextWidth + 2 * kSideBorder;
constexpr int kHeight = kTextHeight + 2 * kEndBorder;
constexpr int kFirstLine = kLines - kHeight; // the interrupt comes when the last is drawn
constexpr int kColumns = 80;

constexpr std::size_t kBankSize = 0x4000;
constexpr std::size_t kRomSize = 2 * kBankSize;
constexpr std::size_t kFontSize = 0x2000;
constexpr std::size_t kTextOffset = 0x3800;  // in the picture's bank
constexpr std::size_t kLowGraphics = 0x2000; // where the coarser pictures start
constexpr std::uint16_t kRegisters = 0x2800; // in bank 2
constexpr int kRomBanks = 2;
constexpr int kRegisterBank = 2;

// What is written to the registers.
constexpr std::uint8_t kSpeaker = 0x01;
constexpr std::uint8_t kTapeOut = 0x04;
constexpr std::uint8_t kGraphics = 0x08;
constexpr std::uint8_t kTapeIn = 0x80;
constexpr std::uint8_t kKeyContacts = 0x7F;

// The joystick unit, VTech's for the Laser 200 and 310 too: an address line for each of its four buffers.
constexpr std::uint8_t kStickPorts = 0x20;
constexpr std::array<std::uint8_t, 4> kStickLines = {0x04, 0x08, 0x01, 0x02};
struct StickContact {
  const char* control;
  const char* host;
  std::size_t buffer;
  std::uint8_t bit;
};
constexpr std::array<StickContact, 12> kStick = {{{"P1 Up", "Pad1 Up, Pad1 LStickUp", 0, 0x01},
                                                  {"P1 Down", "Pad1 Down, Pad1 LStickDown", 0, 0x02},
                                                  {"P1 Left", "Pad1 Left, Pad1 LStickLeft", 0, 0x04},
                                                  {"P1 Right", "Pad1 Right, Pad1 LStickRight", 0, 0x08},
                                                  {"P1 Fire", "Pad1 A", 0, 0x10},
                                                  {"P1 Fire 2", "Pad1 B", 1, 0x10},
                                                  {"P2 Up", "Pad2 Up, Pad2 LStickUp", 2, 0x01},
                                                  {"P2 Down", "Pad2 Down, Pad2 LStickDown", 2, 0x02},
                                                  {"P2 Left", "Pad2 Left, Pad2 LStickLeft", 2, 0x04},
                                                  {"P2 Right", "Pad2 Right, Pad2 LStickRight", 2, 0x08},
                                                  {"P2 Fire", "Pad2 A", 2, 0x10},
                                                  {"P2 Fire 2", "Pad2 B", 3, 0x10}}};

constexpr std::array<std::uint32_t, 16> kColours = {
    0xFF000000, 0xFF00007F, 0xFF007F00, 0xFF007F7F, 0xFF7F0000, 0xFF7F007F, 0xFF7F7F00, 0xFFA0A0A0,
    0xFF7F7F7F, 0xFF0000FF, 0xFF00FF00, 0xFF00FFFF, 0xFFFF0000, 0xFFFF00FF, 0xFFFFFF00, 0xFFFFFFFF};

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr Rom kBasicRom = {"27-0401-00-00.u6", "Laser 350/500/700 BASIC 3.0",
                           "3210fddfab2f4c7855fa902fb8e2fc18d10d48f1", kRomSize};
constexpr Rom kFontRom = {"27-393-00.u10", "Laser 350/500/700 characters", "4650e8e339aad628c0e5d8a1944b21abff793446",
                          kFontSize};

// The ROM's waits for the tape: for its line to go low (&18CC), for any edge (&18AD, for as long as C lasts), and the
// two that measure a cycle (&18D6 and &18EB, for as long as B does).
constexpr std::array<std::uint8_t, 4> kWaitLow = {0xCB, 0x7E, 0x28, 0xFC};
constexpr std::array<std::uint8_t, 11> kWaitEdge = {0xC5, 0x46, 0xA8, 0x78, 0xC1, 0xFA, 0xBC, 0x18, 0x0D, 0x20, 0xF5};
constexpr std::array<std::uint8_t, 6> kMeasureHigh = {0xCB, 0x7E, 0x28, 0x08, 0x10, 0xFA};
constexpr std::array<std::uint8_t, 6> kMeasureLow = {0xCB, 0x7E, 0x20, 0xEB, 0x10, 0xFA};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  return devices::laser500_tape_blocks(image, name);
}

class Laser500;

struct Link {
  Laser500* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// Each pass with the machine's wait states in it.
constexpr std::array<Z80TapeSkip::PollLoop, 4> kPollLoops = {{{kWaitLow, 24 + 5, 3},
                                                              {kWaitEdge, 62 + 16, 8, Cpu::C, false, -1, 1, true},
                                                              {kMeasureHigh, 32 + 7, 4, Cpu::B, false, -1, 0, true},
                                                              {kMeasureLow, 32 + 7, 4, Cpu::B, false, -1, 0, true}}};

bool is_350(const SettingsValues& sync) { return sync.get_string("model") == "laser-350"; }

class Laser500 final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit Laser500(const CoreCreateParams& params)
      : MachineBase("VTech Laser 350/500/700", kClockHz, kFrameCycles), laser350_(is_350(params.sync_settings)),
        cpu_(Link{this}), keyboard_(controller_, laser500::keyboard_rows(laser350_)),
        cassette_({"cas", "bin"}, read_tape, clock_, kClockHz), disks_(kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    disks_always_ = sync.get_string("disks") == "on";
    disks_never_ = sync.get_string("disks") == "off";
    language_ = laser500::language_contacts(sync.get_string("keyboard"));
    font_page_ = laser500::font_page(sync.get_string("keyboard"));
    rom_ = load_rom(params, kBasicRom);
    font_ = load_rom(params, kFontRom);
    first_ram_bank_ = laser350_ ? 3 : 4;
    const std::size_t banks = laser350_ ? 1u : sync.get_string("model") == "laser-700" ? 8u : 4u;
    ram_.resize(banks * kBankSize);
    picture_bank_ = laser350_ ? 0 : 3 * kBankSize;
    picture_.resize(static_cast<std::size_t>(kWidth) * kHeight);
    if (!laser350_) {
      reset_key_ = keyboard_.key_index("Key Reset");
    }
    for (const StickContact& contact : kStick) {
      stick_buttons_.push_back(controller_.add_button(contact.control, "Joysticks"));
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    disks_.attach(bay_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(std::span<std::uint8_t>(ram_).subspan(picture_bank_, kBankSize));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    font_domain_.rebind(std::span<std::uint8_t>(font_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    add_domain(font_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(*this);
    offer<DriveActivity>(disks_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    sample_sticks(input);
    const bool reset = !laser350_ && keyboard_.pressed(reset_key_);
    if (reset && !reset_key_held_) {
      reset_line();
    }
    reset_key_held_ = reset;
    int line = 0;
    int line_end = kLineCycles;
    while (frame_cycle_ < kFrameCycles) {
      cpu_.FlagI = frame_cycle_ < kInterruptCycles;
      waits_ = 0;
      cpu_.ExecuteOne();
      advance_clock(1 + waits_);
      if (frame_cycle_ >= line_end) {
        draw_line(line);
        ++line;
        line_end += kLineCycles;
      }
    }
    while (line < kLines) {
      draw_line(line);
      ++line;
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kWidth, kHeight, kWidth, kWidth, 2 * kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("laser500", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("banks", std::span(banks_));
      archive.sync("mode", mode_);
      archive.sync("two_colours", two_colours_);
      archive.sync("register", register_);
      archive.sync("reset_key_held", reset_key_held_);
      archive.sync("disks_there", disks_there_);
      archive.sync("disks_asked", disks_asked_);
      archive.sync_array("picture", std::span(picture_));
      cpu_.sync_state(archive);
      speaker_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      disks_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Rom& rom) {
    const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
    if (!data || data->size() != rom.size) {
      throw std::runtime_error(std::string("The Laser needs its firmware (") + rom.id + "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.assign(ram_.size(), 0);
    two_colours_ = 0;
    disks_asked_ = false;
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    banks_ = {};
    mode_ = 0;
    write_register(0);
    disks_.reset(clock_);
  }

  // ---- the CPU ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_}, pc, [this](std::uint16_t at) { return peek(at); });
    }
  }

  // ---- memory ----
  [[nodiscard]] int bank_at(std::uint16_t address) const { return banks_[address / kBankSize]; }
  // The place in the RAM of an address, if there is RAM in its window.
  [[nodiscard]] std::optional<std::size_t> ram_at(std::uint16_t address) const {
    const int bank = bank_at(address) - first_ram_bank_;
    if (bank < 0 || static_cast<std::size_t>(bank) >= ram_.size() / kBankSize) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(bank) * kBankSize + address % kBankSize;
  }
  [[nodiscard]] bool registers_at(std::uint16_t address) const {
    return bank_at(address) == kRegisterBank && address % kBankSize >= kRegisters;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const int bank = bank_at(address);
    if (bank < kRomBanks) {
      return rom_[static_cast<std::size_t>(bank) * kBankSize + address % kBankSize];
    }
    if (registers_at(address)) {
      return keys_at(address);
    }
    const auto place = ram_at(address);
    return place ? ram_[*place] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (const auto place = ram_at(address)) {
      ram_[*place] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (!registers_at(address)) {
      return peek(address);
    }
    polled_ = true;
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    return static_cast<std::uint8_t>(keys_at(address) & (tape ? kKeyContacts : 0xFF));
  }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (registers_at(address)) {
      write_register(value);
    } else {
      poke(address, value);
    }
  }

  // The keys on the lines the address holds low: A0 to A7 for the first eight, A10 with a number in A8 and A9 for one
  // of the Laser 500's four more. CP/M reads the two groups at once.
  [[nodiscard]] std::uint8_t keys_at(std::uint16_t address) const {
    constexpr std::uint16_t kMoreLines = 0x400;
    constexpr std::size_t kFirstLines = 8;
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < kFirstLines; ++line) {
      if (((address >> line) & 1) == 0) {
        down |= keyboard_.line(line) | (line == laser500::kLanguageLine ? language_ : 0u);
      }
    }
    if ((address & kMoreLines) == 0) {
      down |= keyboard_.line(kFirstLines + ((address >> 8) & 3u));
    }
    return static_cast<std::uint8_t>((~down & kKeyContacts) | kTapeIn);
  }

  void write_register(std::uint8_t value) {
    register_ = value;
    speaker_.set_level(synth_, sound_time(), (value & kSpeaker) != 0);
    const bool tape = (value & kTapeOut) != 0;
    tape_sound_.set_level(synth_, sound_time(), tape);
    cassette_.output(tape);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    constexpr std::uint8_t kPrinterReady = 0xFE;
    if (port == 0x00) {
      return kPrinterReady;
    }
    if (disk_port(port)) {
      return disks_.read(port, clock_);
    }
    if ((port & 0xF0) == kStickPorts) {
      polled_ = true;
      std::uint8_t closed = 0;
      for (std::size_t buffer = 0; buffer < kStickLines.size(); ++buffer) {
        if ((port & kStickLines[buffer]) == 0) {
          closed = static_cast<std::uint8_t>(closed | sticks_[buffer]);
        }
      }
      return static_cast<std::uint8_t>(~closed);
    }
    return 0xFF;
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (disk_port(port)) {
      disks_.write(port, value, clock_);
      return;
    }
    switch (port) {
    case 0x0D: // any write is the strobe
      printer_.strobe(true);
      printer_.strobe(false);
      break;
    case 0x0E:
      printer_.data(value);
      break;
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      banks_[port & 3u] = value & 0x0F;
      break;
    case 0x44:
      mode_ = value;
      break;
    case 0x45:
      two_colours_ = value;
      break;
    default:
      break;
    }
  }

  // The ROM looks for the interface once, at power-on, and then waits for a disk for ever. So that a machine without
  // one still starts BASIC, the interface is there only if a disk is by then.
  [[nodiscard]] bool disk_port(std::uint8_t port) {
    constexpr std::uint8_t kFirst = 0x10;
    constexpr std::uint8_t kLast = 0x13;
    if (port < kFirst || port > kLast) {
      return false;
    }
    if (!disks_asked_) {
      disks_asked_ = true;
      disks_there_ = disks_always_ || (!disks_never_ && disks_.any_disk());
    }
    return disks_there_;
  }

  void sample_sticks(const InputFrame& input) {
    sticks_ = {};
    for (std::size_t index = 0; index < kStick.size(); ++index) {
      if (input.pressed(stick_buttons_[index])) {
        std::uint8_t& buffer = sticks_[kStick[index].buffer];
        buffer = static_cast<std::uint8_t>(buffer | kStick[index].bit);
      }
    }
  }

  // ---- the picture ----
  // Eight dots or more of two colours, the lowest bit first.
  static std::uint32_t* put_pattern(std::uint32_t* at, std::uint8_t pattern, std::uint8_t colours, int width) {
    const std::array<std::uint32_t, 2> colour = {kColours[colours & 0x0Fu], kColours[colours >> 4]};
    for (int bit = 0; bit < 8; ++bit) {
      at = std::fill_n(at, width, colour[(pattern >> bit) & 1u]);
    }
    return at;
  }
  // Two dots of any colour, the low half first.
  static std::uint32_t* put_pair(std::uint32_t* at, std::uint8_t pair) {
    constexpr int kDotWidth = 4;
    at = std::fill_n(at, kDotWidth, kColours[pair & 0x0Fu]);
    return std::fill_n(at, kDotWidth, kColours[pair >> 4]);
  }

  void draw_line(int line) {
    const int row = line - kFirstLine;
    if (row < 0) {
      return;
    }
    std::uint32_t* at = picture_.data() + static_cast<std::ptrdiff_t>(row) * kWidth;
    const std::uint32_t border = kColours[mode_ >> 4];
    const int y = row - kEndBorder;
    if (y < 0 || y >= kTextHeight) {
      std::fill_n(at, kWidth, border);
      return;
    }
    at = std::fill_n(at, kSideBorder, border);
    at = (register_ & kGraphics) != 0 ? draw_graphics(at, static_cast<std::size_t>(y))
                                      : draw_text(at, static_cast<std::size_t>(y));
    std::fill_n(at, kSideBorder, border);
  }

  // Where a row of characters is, or of a picture's cells: eight blocks of 256 bytes, three rows in each.
  static constexpr std::size_t row_offset(std::size_t row) { return ((row & 7) << 8) + (row >> 3) * kColumns; }

  std::uint32_t* draw_text(std::uint32_t* at, std::size_t y) const {
    const std::uint8_t* row = ram_.data() + picture_bank_ + kTextOffset + row_offset(y >> 3);
    const bool wide = (mode_ & 1) == 0;
    for (std::size_t column = 0; column < kColumns; column += wide ? 2 : 1) {
      const std::uint8_t pattern = font_[font_page_ + row[column] * std::size_t{8} + (y & 7)];
      at = put_pattern(at, pattern, wide ? row[column + 1] : two_colours_, wide ? 2 : 1);
    }
    return at;
  }

  std::uint32_t* draw_graphics(std::uint32_t* at, std::size_t y) const {
    const std::uint8_t* bank = ram_.data() + picture_bank_;
    const unsigned mode = mode_ & 7u;
    if (mode < 4) { // a byte for every column and line
      const std::uint8_t* row = bank + ((y & 7) << 11) + row_offset(y >> 3);
      for (std::size_t column = 0; column < kColumns; column += mode == 2 ? 2 : 1) {
        if (mode == 3) {
          at = put_pair(at, row[column]);
        } else if (mode == 2) {
          at = put_pattern(at, row[column], row[column + 1], 2);
        } else {
          at = put_pattern(at, row[column], two_colours_, 1);
        }
      }
      return at;
    }
    if (mode < 6) { // each line twice
      const std::size_t half = y >> 1;
      const std::uint8_t* row = bank + kLowGraphics + ((half & 3) << 11) + row_offset(half >> 2);
      for (std::size_t column = 0; column < kColumns; ++column) {
        at = put_pair(at, row[column]);
      }
      return at;
    }
    constexpr std::size_t kHalf = kColumns / 2;
    const std::uint8_t* row =
        bank + kLowGraphics + (((y >> 1) & 3) << 11) + ((y & 1) << 7) + (((y >> 3) & 7) << 8) + (y >> 6) * kHalf;
    for (std::size_t column = 0; column < kHalf; column += mode == 7 ? 2 : 1) {
      at = mode == 7 ? put_pattern(at, row[column], row[column + 1], 4) : put_pattern(at, row[column], two_colours_, 2);
    }
    return at;
  }

  // ---- emu::OnScreenKeyboard and emu::DriveLight ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {laser350_ ? "laser350" : "laser500"}; }
  [[nodiscard]] bool light_on() const override { return disks_.busy() || cassette_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_.busy() ? "Disk" : cassette_.light_label(); }

  bool laser350_;
  Cpu cpu_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  laser500::DiskUnit disks_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::OneBitBeeper speaker_{"speaker"};
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> ram_;
  int first_ram_bank_ = 0;
  std::size_t picture_bank_ = 0; // in the RAM
  std::size_t font_page_ = 0;    // the language's set in the characters' ROM
  std::vector<std::uint32_t> picture_;
  std::vector<std::size_t> stick_buttons_;
  std::array<std::uint8_t, 4> sticks_{};
  std::size_t reset_key_ = 0;
  bool reset_key_held_ = false;
  std::uint8_t language_ = 0;
  std::array<std::uint8_t, 4> banks_{};
  std::uint8_t mode_ = 0;
  std::uint8_t two_colours_ = 0;
  std::uint8_t register_ = 0;
  bool disks_always_ = false;
  bool disks_never_ = false;
  bool disks_there_ = false;
  bool disks_asked_ = false; // the ROM has looked for the interface since power-on
  bool accelerate_ = true;
  int waits_ = 0; // of this T-state

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow, false, 1};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain font_domain_{"Character ROM", std::span<std::uint8_t>{}, false};
};

// The machine holds the CPU for one more T-state at every access to its memory or its ports, measured on a real one
// (MAME's reports 07094 and 07141).
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  ++machine_->waits_;
  return machine_->peek(address);
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  ++machine_->waits_;
  machine_->debug_.ram_access(address, false);
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  ++machine_->waits_;
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  ++machine_->waits_;
  return machine_->read_port(static_cast<std::uint8_t>(port));
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  ++machine_->waits_;
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }

class Laser500Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "laser500",
        "",
        "Laser 350, 500 and 700",
        "VTech Laser 500",
        "Vitrine contributors",
        "VTech's second family of home computers: a Z80, 80 columns and sixteen colours, tapes, "
        "and disks with VT-DOS or CP/M.",
        "VTech",
        1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"laser-350", "Zilog Z80A, 3.69 MHz", "gate array, 640x192, 16 colours", "speaker", "16K",
         "cassette, 5.25\" disks"},
        {"laser-500", "Zilog Z80A, 3.69 MHz", "gate array, 640x192, 16 colours", "speaker", "64K",
         "cassette, 5.25\" disks"},
        {"laser-700", "Zilog Z80A, 3.69 MHz", "gate array, 640x192, 16 colours", "speaker", "128K",
         "cassette, 5.25\" disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum(
          "model", "Model",
          "The Laser 350 has 16K and a small keyboard, the 500 64K, the 700 128K and the disk interface built "
          "in.",
          "laser-500", {{"laser-350", "Laser 350"}, {"laser-500", "Laser 500"}, {"laser-700", "Laser 700"}});
      schema.add_enum("keyboard", "Keyboard",
                      "Which country's keys the machine has. The keys keep their places on the PC's keyboard.",
                      "english", {{"english", "English"}, {"french", "French"}, {"german", "German"}});
      schema.add_enum("disks", "Disk drives",
                      "With drives and no disk the machine waits for one and never starts BASIC. Automatic: the drives "
                      "are connected if a disk is in when the machine is switched on.",
                      "auto", {{"auto", "Automatic"}, {"on", "Connected"}, {"off", "None"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Speaker volume", "The machine's own speaker.", 60, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Rom& rom : {kBasicRom, kFontRom}) {
        list.push_back({rom.id, rom.label, true, {{rom.sha1, rom.size, rom.label}}});
      }
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(laser500::keyboard_rows(false));
    for (const StickContact& contact : kStick) {
      bindings[contact.control] = contact.host;
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Laser500>(params);
  }
};

} // namespace

const emu::CoreFactory& laser500_factory() {
  static const Laser500Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
