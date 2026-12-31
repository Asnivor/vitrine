// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/sharp/pc1500.cpp (BSD-3-Clause, Sandro Ronco), for the memory map, the keys' wiring
// and the display's layout
// Modifications: written anew as a machine of Vitrine's

// Sharp's PC-1500 (1981), sold by Tandy as the TRS-80 PC-2: a pocket computer with BASIC, an LH5801 at 1.3 MHz, a
// liquid crystal display of 156 by 7 dots and a sounder.
//
//   0000-3FFF  a memory module: the CE-161's 16K, or the first 2K of the CE-155's 8K at 3800
//   4000-47FF  RAM; 4800-5FFF a module's (the CE-151's 4K, the rest of the CE-155's)
//   7600-77FF  the display's memory and the system's; 7800-7BFF the system's RAM
//   C000-FFFF  the system ROM
//   second space (ME1): F000-F00F the LH5810
//
// With the CE-150 (the printer and cassette interface the computer sits in): its ROM at A000-BFFF in the first of the
// two banks that the processor's PV flip-flop chooses, and its own LH5810 in the second space at B000. Its ROM brings
// CSAVE and CLOAD: the tape is written by the computer's LH5810 as two tones and read at its port B, bit 2. The
// plotter is not built: the ROM finds its pens in place and its motors turn nothing.
//
// The LH5810's port A chooses the keys' columns, which the processor reads at its own input pins. Port B: bit 7 the
// ON key, bits 5-6 the clock chip, bit 3 the export model's link. Port C: the clock chip's lines, bit 6 the sounder.
//
// See docs/pc1500.md.

#include "cores/pc1500/pc1500.h"

#include "cores/shared/cassette.h"
#include "cores/shared/lh5801_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/lh5801/lh5801.h"
#include "devices/io/lh5810/lh5810.h"
#include "devices/io/upd1990a/upd1990a.h"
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

constexpr int kClockHz = 1'300'000; // the 2.6 MHz crystal halved: the processor's machine cycles
constexpr int kFramesASecond = 50;
constexpr int kFrameCycles = kClockHz / kFramesASecond;

constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kRamSize = 0x8000;
constexpr std::size_t kInterfaceRomSize = 0x2000;
constexpr std::uint16_t kRom = 0xC000, kDisplay = 0x7600, kPorts = 0xF000;
constexpr std::uint16_t kInterfaceRom = 0xA000, kInterfacePorts = 0xB000; // the CE-150's
constexpr std::uint8_t kPenAtBlack = 0x04; // of the CE-150's port B: what its ROM looks for as it tries the pens

// The display: 156 columns of 7 dots, each dot `kDot` pixels; the indicators above.
constexpr int kColumns = 156;
constexpr int kRows = 7;
constexpr int kDot = 4;
constexpr int kMargin = 12;
constexpr int kIndicatorHeight = 10;
constexpr int kWidth = kColumns * kDot + 2 * kMargin;
constexpr int kGlassTop = kMargin + kIndicatorHeight + 8;
constexpr int kHeight = kGlassTop + kRows * kDot + kMargin;
constexpr std::uint32_t kGlass = 0xFF8A9294u, kDotOn = 0xFF322D3Cu, kDotOff = 0xFF83888Bu;

// The indicators: the bit of the two bytes, and where the word is on the glass.
struct Mark {
  int bit;
  int x;
  std::string_view text;
};
constexpr std::array<Mark, 14> kMarks{{{0, 0, "BUSY"},
                                       {1, 44, "SHIFT"},
                                       {2, 96, "SML"},
                                       {3, 96, "SMALL"},
                                       {7, 150, "DEF"},
                                       {6, 190, "I"},
                                       {5, 206, "II"},
                                       {4, 230, "III"},
                                       {8, 300, "DE"},
                                       {9, 316, "G"},
                                       {10, 324, "RAD"},
                                       {12, 420, "RESERVE"},
                                       {13, 540, "PRO"},
                                       {14, 590, "RUN"}}};

MatrixKey key(const char* control, const char* label, const char* shifted, int column, int row, const char* host,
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

// The keys by the column that port A chooses and the bit that the processor reads, laid out as on the machine: a
// typewriter's on the left, a calculator's on the right. SHIFT is pressed and let go before the key it changes.
std::vector<MatrixRow> keyboard_rows() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key DEF", "DEF", "", 6, 4, "Left Alt", 2.0f, kModifier),
        key("Key F1", "F1", "!", 1, 4, "F1", 1.0f, kModifier), key("Key F2", "F2", "\"", 4, 4, "F2", 1.0f, kModifier),
        key("Key F3", "F3", "#", 5, 4, "F3", 1.0f, kModifier), key("Key F4", "F4", "$", 7, 4, "F4", 1.0f, kModifier),
        key("Key F5", "F5", "%", 2, 4, "F5", 1.0f, kModifier), key("Key F6", "F6", "&", 3, 4, "F6", 1.0f, kModifier),
        key("Key SHIFT", "SHIFT", "", 0, 4, "Left Shift, Right Shift", 3.0f, MatrixKey::kShift),
        key("Key OFF", "OFF", "", 1, 2, "End", 2.0f, kAccent), key("Key ON", "ON", "", -1, 0, "F12", 2.0f, kAccent)},
       0.0f},
      {{key("Key Q", "Q", "", 6, 5, "Q"), key("Key W", "W", "", 1, 5, "W"), key("Key E", "E", "", 4, 5, "E"),
        key("Key R", "R", "", 5, 5, "R"), key("Key T", "T", "", 7, 5, "T"), key("Key Y", "Y", "", 0, 5, "Y"),
        key("Key U", "U", "", 2, 5, "U"), key("Key I", "I", "", 3, 5, "I"), key("Key O", "O", "", 3, 2, "O"),
        key("Key P", "P", "", 5, 2, "P"), key("Key 7", "7", "", 2, 2, "7"), key("Key 8", "8", "", 0, 2, "8"),
        key("Key 9", "9", "", 7, 2, "9"), key("Key /", "/", "?", 4, 2, "/, Keypad /"),
        key("Key CL", "CL", "CA", 6, 2, "Delete", 1.0f, kAccent)},
       0.0f},
      {{key("Key A", "A", "", 6, 3, "A"), key("Key S", "S", "", 1, 3, "S"), key("Key D", "D", "", 4, 3, "D"),
        key("Key F", "F", "", 5, 3, "F"), key("Key G", "G", "", 7, 3, "G"), key("Key H", "H", "", 0, 3, "H"),
        key("Key J", "J", "", 2, 3, "J"), key("Key K", "K", "", 3, 3, "K"), key("Key L", "L", "", 3, 1, "L", 1.75f),
        key("Key 4", "4", "", 2, 1, "4"), key("Key 5", "5", "", 0, 1, "5"), key("Key 6", "6", "", 7, 1, "6"),
        key("Key *", "*", ":", 4, 1, "Keypad *"), key("Key MODE", "MODE", "", 6, 1, "Home", 1.0f, kModifier)},
       0.25f},
      {{key("Key Z", "Z", "", 6, 6, "Z"), key("Key X", "X", "", 1, 6, "X"), key("Key C", "C", "", 4, 6, "C"),
        key("Key V", "V", "", 5, 6, "V"), key("Key B", "B", "", 7, 6, "B"), key("Key N", "N", "", 0, 6, "N"),
        key("Key M", "M", "", 2, 6, "M"), key("Key (", "(", "<", 3, 6, "["), key("Key )", ")", ">", 3, 0, "]", 1.5f),
        key("Key 1", "1", "", 2, 0, "1"), key("Key 2", "2", "", 0, 0, "2"), key("Key 3", "3", "", 7, 0, "3"),
        key("Key -", "-", ",", 1, 1, "-, Keypad -"),
        key("Key Left", "◄", "DEL", 5, 1, "Left, Backspace", 1.0f, kModifier)},
       0.5f},
      {{key("Key SML", "SML", "", 6, 7, "Caps Lock", 1.0f, kModifier),
        key("Key RESERVE", "⇕", "", 1, 7, "Page Up", 1.0f, kModifier),
        key("Key RCL", "RCL", "", 4, 7, "Page Down", 1.0f, kModifier),
        key("Key SPACE", "SPACE", "^", 5, 7, "Space", 2.0f), key("Key Down", "↓", "π", 7, 7, "Down", 1.0f, kModifier),
        key("Key Up", "↑", "√", 0, 7, "Up", 1.0f, kModifier),
        key("Key ENTER", "ENTER", "", 3, 7, "Return, Keypad Enter", 3.0f, kModifier), key("Key 0", "0", "", 2, 7, "0"),
        key("Key .", ".", "", 1, 0, "."), key("Key =", "=", "@", 5, 0, "="), key("Key +", "+", ";", 4, 0, "Keypad +"),
        key("Key Right", "►", "INS", 6, 0, "Right", 1.0f, kModifier)},
       0.0f},
  };
}

std::vector<std::uint8_t> rom_of(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The PC-1500 needs its ROM (") + id + "): see the firmware manager.");
  }
  return {data->begin(), data->end()};
}

std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The PC-1500's tapes are WAV and CSW recordings");
}

} // namespace

class Pc1500 final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::Lh5801<Pc1500>;
  friend Cpu;

public:
  explicit Pc1500(const CoreCreateParams& params)
      : MachineBase("PC-1500", kClockHz, kFrameCycles), rom_(rom_of(params, "pc1500.system", kRomSize)), cpu_(*this),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        cassette_({}, no_other_tapes, clock_, kClockHz),
        listing_slot_(
            {"listing", "BASIC listing", {"bas", "txt"}, false},
            [](std::span<const std::uint8_t> /*image*/, const std::string& /*name*/) {},
            [](std::span<const std::uint8_t> /*image*/, const std::string& /*name*/, bool /*restored*/) {}),
        keyboard_(controller_, keyboard_rows()), on_key_(keyboard_.key_index("Key ON")) {
    // The CE-150, where its ROM is to hand: without it the machine is the computer alone.
    if (params.sync_settings.get_bool("ce150")) {
      if (auto data = params.firmware ? params.firmware("pc1500.ce150") : std::nullopt;
          data && data->size() == kInterfaceRomSize) {
        interface_rom_.assign(data->begin(), data->end());
      }
    }
    const std::string memory = params.sync_settings.get_string("memory");
    const auto have = [&](std::uint16_t from, std::uint16_t to) {
      for (std::size_t page = from >> 11; page <= static_cast<std::size_t>(to >> 11); ++page) {
        present_[page] = true;
      }
    };
    have(0x4000, 0x47FF);
    have(0x7000, 0x7FFF);
    if (memory == "ce151") {
      have(0x4800, 0x57FF); // 4K
    } else if (memory == "ce155") {
      have(0x3800, 0x3FFF); // 8K in two pieces
      have(0x4800, 0x5FFF);
    } else if (memory == "ce161") {
      have(0x0000, 0x3FFF); // 16K
    }
    add_power_buttons();
    if (!interface_rom_.empty()) {
      cassette_.add_buttons(controller_);
      cassette_.set_slot_number(bay_.attach(cassette_));
      offer<TapeDeckStatus>(cassette_);
      offer<DriveLight>(cassette_);
    }
    bay_.attach(listing_slot_);
    offer<MediaBay>(bay_);
    add_domain(ram_domain_);
    add_domain(display_domain_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    const bool on = keyboard_.pressed(on_key_);
    if (on && !on_held_ && !powered_) {
      switch_on();
    }
    on_held_ = on;
    while (frame_cycle_ < kFrameCycles) {
      int cycles = 16;
      if (powered_ && !reset_held_) {
        cpu_.set_mi(ports_.interrupt(port_b_in()));
        cycles = cpu_.step();
        if (!cpu_.bf()) {
          powered_ = false; // OFF: until the ON key
          sounder_.set_level(synth_, sound_time(), false);
        }
      }
      calendar_.advance(cycles, kClockHz);
      ports_.advance(cycles);
      advance_clock(cycles);
      if (const bool tone = ports_.serial_out(); tone != tape_out_) {
        tape_out_ = tone;
        cassette_.output(tone);
      }
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sounder_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pc1500", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      ports_.sync_state(archive);
      interface_ports_.sync_state(archive);
      cassette_.sync_state(archive);
      archive.sync("tape_out", tape_out_);
      calendar_.sync_state(archive);
      sounder_.sync_state(archive);
      archive.sync("powered", powered_);
      archive.sync("on_held", on_held_);
      if (archive.section_version() >= 2) {
        listing_slot_.sync_state(archive);
      }
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    cpu_.power_on();
    switch_on();
  }
  void reset_line() override { switch_on(); }
  void switch_on() {
    powered_ = true;
    ports_.reset();
    interface_ports_.reset();
    cpu_.set_bf();
    cpu_.reset();
  }

  // ---- the processor's bus ----
  [[nodiscard]] static std::size_t ram_at(std::uint16_t address) {
    if (address >= 0x7800) {
      return 0x7800 | (address & 0x03FF);
    }
    if (address >= 0x7000) {
      return kDisplay | (address & 0x01FF);
    }
    return address;
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address, bool me1) {
    if (me1) {
      if ((address & 0xFFF0) == kPorts) {
        return ports_.read(address, 0xFF, port_b_in());
      }
      if (!interface_rom_.empty() && (address & 0xFFF0) == kInterfacePorts) {
        return interface_ports_.read(address, 0xFF, kPenAtBlack); // and the battery is good, no key is down
      }
      return 0xFF;
    }
    if (!cpu_.opcode_fetch() && address < kRamSize && present_[address >> 11]) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  // The first space, where nothing notices being read.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRom) {
      return rom_[address - kRom];
    }
    if (address >= kInterfaceRom) {
      // the PV flip-flop chooses between two banks of 8000-BFFF: the CE-150's ROM is in the first
      return interface_rom_.empty() || cpu_.pv() ? std::uint8_t{0xFF} : interface_rom_[address - kInterfaceRom];
    }
    if (address < kRamSize && present_[address >> 11]) {
      return ram_[ram_at(address)];
    }
    return 0xFF;
  }
  void write(std::uint16_t address, std::uint8_t value, bool me1) {
    if (me1) {
      if ((address & 0xFFF0) == kPorts) {
        debug_.port_write(address, value);
        ports_.write(address, value);
        ports_changed();
      } else if (!interface_rom_.empty() && (address & 0xFFF0) == kInterfacePorts) {
        debug_.port_write(address, value);
        interface_ports_.write(address, value); // the remote relays of port A are not followed: Play runs the tape
      }
      return;
    }
    if (address < kRamSize && present_[address >> 11]) {
      debug_.ram_access(address, true);
      ram_[ram_at(address)] = value;
    }
  }
  // The keys of the columns that port A holds low.
  [[nodiscard]] std::uint8_t input() {
    polled_ = true;
    const std::uint8_t columns = ports_.port_a();
    std::uint32_t pressed = 0;
    for (unsigned column = 0; column < 8; ++column) {
      if ((columns >> column & 1) == 0) {
        pressed |= keyboard_.line(column);
      }
    }
    return static_cast<std::uint8_t>(~pressed);
  }

  void instruction_start(std::uint16_t pc) { debug_.instruction(pc, false); }

  [[nodiscard]] std::uint8_t port_b_in() {
    std::uint8_t value = 0x08; // the export model
    if (cassette_.ear()) {
      value |= 0x04;
    }
    if ((frame_cycle_ / (kClockHz / 128)) % 2 != 0) {
      value |= 0x20; // the clock chip's 64 Hz
    }
    if (calendar_.output()) {
      value |= 0x40;
    }
    if (on_held_) {
      value |= 0x80;
    }
    return value;
  }
  void ports_changed() {
    const std::uint8_t c = ports_.port_c();
    calendar_.pins(((c >> 3) & 7) | ((c & 1) != 0 ? 8 : 0), (c & 2) != 0, (c & 4) != 0);
    sounder_.set_level(synth_, sound_time(), (c & 0x40) != 0);
  }

  // ---- the display ----
  void fill(int x, int y, int width, int height, std::uint32_t colour) {
    for (int row = y; row < y + height; ++row) {
      std::fill_n(framebuffer_.begin() + static_cast<std::ptrdiff_t>(row) * kWidth + x, width, colour);
    }
  }
  // The display's memory is two pages of 78 bytes: a byte's low half is four dots of a column in the left half of the
  // glass, its high half four of a column in the right; even bytes are the upper four rows, odd ones the lower.
  void draw() {
    std::fill(framebuffer_.begin(), framebuffer_.end(), kGlass);
    columns_.fill(0);
    const bool shown = powered_ && cpu_.display_on();
    for (int page = 0; page < 2; ++page) {
      for (int at = 0; at < 0x4E; ++at) {
        const std::uint8_t data = shown ? ram_[kDisplay + static_cast<std::size_t>(page) * 0x100 + at] : 0;
        const int column = at / 2 + 39 * page;
        const int shift = (at & 1) != 0 ? 4 : 0;
        columns_[static_cast<std::size_t>(column)] |= static_cast<std::uint8_t>((data & 0x0F) << shift);
        columns_[static_cast<std::size_t>(column + 78)] |= static_cast<std::uint8_t>((data >> 4) << shift);
      }
    }
    for (int column = 0; column < kColumns; ++column) {
      for (int row = 0; row < kRows; ++row) {
        const bool on = (columns_[static_cast<std::size_t>(column)] >> row & 1) != 0;
        fill(kMargin + column * kDot, kGlassTop + row * kDot, kDot - 1, kDot - 1, on ? kDotOn : kDotOff);
      }
    }
    // The indicators are words above the dots, each a bit of the two bytes after the first page's dots.
    const unsigned marks = shown ? ram_[kDisplay + 0x4E] | ram_[kDisplay + 0x4F] << 8 : 0u;
    for (const Mark& mark : kMarks) {
      if ((marks >> mark.bit & 1) != 0) {
        word(mark.text, kMargin + mark.x, kMargin);
      }
    }
    columns_[kColumns] = static_cast<std::uint8_t>(marks);
    columns_[kColumns + 1] = static_cast<std::uint8_t>(marks >> 8);
  }

  // A word of the indicators, in letters of three dots by five, two pixels a dot.
  void word(std::string_view text, int x, int y) {
    constexpr std::string_view kLetters = "ABDEFGHILMNOPRSTUVY";
    constexpr std::array<std::uint16_t, 19> kShapes{0x2BED, 0x6BAE, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED,
                                                    0x7497, 0x4927, 0x5FED, 0x6B6D, 0x2B6A, 0x6BA4, 0x6BAD,
                                                    0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5A92};
    for (const char letter : text) {
      const auto at = kLetters.find(letter);
      if (at != std::string_view::npos) {
        const std::uint16_t shape = kShapes[at]; // fifteen bits, the top row first
        for (int dot = 0; dot < 15; ++dot) {
          if ((shape >> (14 - dot) & 1) != 0) {
            fill(x + dot % 3 * 2, y + dot / 3 * 2, 2, 2, kDotOn);
          }
        }
      }
      x += 8;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cc40"}; }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> interface_rom_; // the CE-150's, empty without it
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<bool, 16> present_{}; // which 2K pages of 0000-7FFF hold RAM
  Cpu cpu_;
  Lh5801Debug<Cpu> debug_;
  devices::Lh5810 ports_;
  devices::Lh5810 interface_ports_; // the CE-150's
  Cassette cassette_;
  ImageSlot listing_slot_;
  SlotBay bay_;
  bool tape_out_ = false;
  devices::Upd1990a calendar_;
  devices::OneBitBeeper sounder_{"sounder"};
  MatrixKeyboard keyboard_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kGlass);
  std::array<std::uint8_t, kColumns + 2> columns_{}; // the glass's columns of dots and the indicators, for tests
  const std::size_t on_key_;

  bool powered_ = true;
  bool on_held_ = false;

  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain display_domain_{"Display", std::span(columns_), false};
};

namespace {

class Pc1500Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pc1500",
                                "",
                                "Sharp PC-1500",
                                "PC-1500",
                                "Peter Trauner, Sandro Ronco, Vitrine contributors",
                                "Sharp's pocket computer of 1981 with BASIC, which Tandy sold as the TRS-80 PC-2.",
                                "Sharp",
                                1981};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Sharp LH5801, 1.3 MHz", "liquid crystal: 156 by 7 dots", "a sounder", "2K, and 4K to 16K in a module",
         "cassettes (with the CE-150), BASIC listings (.bas, .txt)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("memory", "Memory module", "The RAM that a module in the back adds to the machine's 2K.", "ce155",
                      {{"none", "None: 1850 bytes free"},
                       {"ce151", "CE-151: 4K more"},
                       {"ce155", "CE-155: 8K more"},
                       {"ce161", "CE-161: 16K more"}});
      schema.add_bool("ce150", "CE-150 interface",
                      "Sharp's printer and cassette interface, which the computer sits in: "
                      "it brings CSAVE and CLOAD. It needs its own ROM.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The sounder.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pc1500.system",
         "PC-1500: system ROM",
         true,
         {{"4bf748ba4d7c2b7cd7da7f3fdefcdd2e4cd41c4e", kRomSize, "sys1500.rom"}}},
        {"pc1500.ce150",
         "CE-150 printer and cassette interface: its ROM",
         false,
         {{"a3aa02a641a46c27c0d4c0dc025b0dbe9b5b79c8", kInterfaceRomSize, "ce-150.rom"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pc1500>(params);
  }
};

} // namespace

const emu::CoreFactory& pc1500_factory() {
  static const Pc1500Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
