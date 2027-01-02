// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ti/ti74.cpp and src/devices/cpu/tms7000/tms7000.cpp (BSD-3-Clause, hap), for the
// memory map, the TMS70C46's own registers, the keys' wiring and the displays' layouts
// Modifications: written anew as a machine of Vitrine's

// Texas Instruments' TI-74 BASICALC (1985) and TI-95 PROCALC (1986): the CC-40 made smaller. A TMS70C46 at 4 MHz (a
// TMS70C40 with registers of TI's own round it), 8K of RAM, a system ROM of 32K, an HD44780 and a cartridge port. The
// TI-74 is a BASIC computer that is also a calculator; the TI-95 is a keystroke-programmable calculator with a line of
// menu words over its function keys.
//
//   0000-007F  the processor's own RAM, 0100-010B its ports and timers
//   010C  the TMS70C46's port E: the keys' columns
//   010E, 010F  the dock bus (nothing is on it); 0118 its control register
//   1000, 1001  the HD44780
//   2000-3FFF  RAM
//   4000-BFFF  the cartridge
//   C000-DFFF  the system ROM, one of four pages of 8K
//   F000-FFFF  the processor's own ROM
//
// Port A reads the keys' rows. Port B: bits 0-1 the system ROM's page, bit 2 keeps the power on.
// The batteries' "good" is the INT1 line.
//
// The TI-74's display is the CC-40's: two lines of sixteen shown as one of 31, with indicators from the last place.
// The TI-95's glass has the first line's sixteen characters below, and the second line's fifteen above them as five
// words of three for the function keys.
//
// See docs/ti74.md.

#include "cores/ti74/ti74.h"

#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/tms7000_debug.h"
#include "devices/cpu/tms7000/tms7000.h"
#include "devices/video/hd44780/hd44780.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 4'000'000;
constexpr int kFramesASecond = 60;
constexpr int kFrameCycles = kClockHz / kFramesASecond;
constexpr int kCpuDivider = 2;

constexpr std::size_t kCpuRomSize = 0x1000;
constexpr std::size_t kSystemRomSize = 0x8000;
constexpr std::size_t kSystemPage = 0x2000;
constexpr std::size_t kCartridgeSize = 0x8000;
constexpr std::size_t kRamSize = 0x2000;

constexpr std::uint16_t kKeyColumns = 0x010C, kControl = 0x0118;
constexpr std::uint16_t kDisplay = 0x1000, kRam = 0x2000, kCartridge = 0x4000, kSystemRom = 0xC000, kCpuRom = 0xF000;
constexpr std::uint8_t kPowerOn = 0x04; // of port B

// The display: 31 places of 5 by 8 dots, six dots apart, each dot `kDot` pixels; the indicators above and below.
constexpr int kPlaces = 31;
constexpr int kDot = 4;
constexpr int kMargin = 12;
constexpr int kIndicatorHeight = 10;
constexpr int kWidth = kPlaces * 6 * kDot + 2 * kMargin;
constexpr int kGlassTop = kMargin + kIndicatorHeight + 6;
constexpr int kHeight = kGlassTop + 14 + 9 * kDot + 6 + kIndicatorHeight + kMargin;
constexpr std::uint32_t kGlass = 0xFF8A9294u, kDotOn = 0xFF322D3Cu, kDotOff = 0xFF83888Bu;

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

[[nodiscard]] bool is_95(const SettingsValues& sync) { return sync.get_string("model") == "ti95"; }

// The TI-74's keys by the column that port E chooses and the row that port A reads: a typewriter's on the left, a
// calculator's on the right.
std::vector<MatrixRow> keyboard_rows_74() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key MODE", "MODE", "", 5, 4, "Page Up", 1.0f, kModifier),
        key("Key BREAK", "BREAK", "", 4, 4, "End", 1.0f, kModifier),
        key("Key RUN", "RUN", "", 3, 4, "Home", 1.0f, kModifier),
        key("Key CLR", "CLR", "UCL", 3, 2, "Delete", 1.0f, kModifier),
        key("Key Left", "←", "", 0, 3, "Left, Backspace", 1.0f, kModifier),
        key("Key Right", "→", "", 1, 3, "Right", 1.0f, kModifier), key("Key Up", "↑", "", 2, 3, "Up", 1.0f, kModifier),
        key("Key Down", "↓", "", 3, 3, "Down", 1.0f, kModifier),
        key("Key OFF", "OFF", "", 6, 4, "Page Down", 1.0f, kAccent),
        key("Key ON", "ON", "", -1, 0, "F12", 1.0f, kAccent)},
       0.0f},
      {{key("Key Q", "Q", "", 6, 5, "Q"), key("Key W", "W", "", 5, 5, "W"), key("Key E", "E", "", 4, 5, "E"),
        key("Key R", "R", "", 3, 5, "R"), key("Key T", "T", "", 2, 5, "T"), key("Key Y", "Y", "", 1, 5, "Y"),
        key("Key U", "U", "", 0, 5, "U"), key("Key I", "I", "", 0, 2, "I"), key("Key O", "O", "", 1, 2, "O"),
        key("Key P", "P", "", 2, 2, "P"), key("Key 7", "7", "'", 4, 3, "7"), key("Key 8", "8", "(", 5, 3, "8"),
        key("Key 9", "9", ")", 6, 3, "9"), key("Key /", "/", "", 7, 3, "Keypad /, /")},
       0.0f},
      {{key("Key A", "A", "", 6, 6, "A"), key("Key S", "S", "", 5, 6, "S"), key("Key D", "D", "", 4, 6, "D"),
        key("Key F", "F", "", 3, 6, "F"), key("Key G", "G", "", 2, 6, "G"), key("Key H", "H", "", 1, 6, "H"),
        key("Key J", "J", "", 0, 6, "J"), key("Key K", "K", "", 0, 1, "K"), key("Key L", "L", "", 1, 1, "L"),
        key("Key ;", ";", ":", 2, 1, ";"), key("Key 4", "4", "$", 4, 2, "4"), key("Key 5", "5", "%", 5, 2, "5"),
        key("Key 6", "6", "^", 6, 2, "6"), key("Key *", "*", "", 7, 2, "Keypad *")},
       0.25f},
      {{key("Key Z", "Z", "", 5, 7, "Z"), key("Key X", "X", "", 4, 7, "X"), key("Key C", "C", "", 3, 7, "C"),
        key("Key V", "V", "", 2, 7, "V"), key("Key B", "B", "", 1, 7, "B"), key("Key N", "N", "", 0, 7, "N"),
        key("Key M", "M", "", 0, 0, "M"), key("Key ,", ",", "<", 1, 0, ","),
        key("Key SPACE", "SPACE", "", 2, 0, "Space", 2.0f), key("Key 1", "1", "!", 4, 1, "1"),
        key("Key 2", "2", "\"", 5, 1, "2"), key("Key 3", "3", "#", 6, 1, "3"),
        key("Key -", "-", "", 7, 1, "Keypad -, -")},
       0.5f},
      {{key("Key SHIFT", "SHIFT", "", 7, 7, "Left Shift, Right Shift", 1.5f, MatrixKey::kShift),
        key("Key CTL", "CTL", "", 7, 6, "Left Ctrl", 1.5f, kModifier),
        key("Key FN", "FN", "", 7, 5, "Left Alt", 1.5f, kModifier),
        key("Key ENTER", "ENTER", "=", 3, 0, "Return, Keypad Enter", 3.5f, kModifier),
        key("Key 0", "0", "&", 5, 0, "0"), key("Key .", ".", ">", 6, 0, "."), key("Key +/-", "+/-", "?", 4, 0, "="),
        key("Key +", "+", "", 7, 0, "Keypad +")},
       0.0f},
  };
}

// The TI-95's: five keys for the menu's words under the display, a calculator's keys, and the alphabet as their
// second meaning with ALPHA.
std::vector<MatrixRow> keyboard_rows_95() {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  return {
      {{key("Key F1", "F1", "", 2, 0, "F1", 1.0f, kModifier), key("Key F2", "F2", "", 3, 0, "F2", 1.0f, kModifier),
        key("Key F3", "F3", "", 4, 0, "F3", 1.0f, kModifier), key("Key F4", "F4", "", 5, 0, "F4", 1.0f, kModifier),
        key("Key F5", "F5", "", 6, 0, "F5", 1.0f, kModifier),
        key("Key HELP", "HELP", "", 0, 4, "Page Up", 1.0f, kModifier),
        key("Key ALPHA", "ALPHA", "", 1, 4, "Left Alt", 1.0f, kModifier),
        key("Key LEARN", "LEARN", "", 2, 4, "Left Ctrl", 1.0f, kModifier),
        key("Key OLD", "OLD", "", 3, 4, "Insert", 1.0f, kModifier),
        key("Key RUN", "RUN", "SPACE", 4, 4, "Space", 1.0f, kModifier),
        key("Key Left", "←", "", 5, 4, "Left, Backspace", 1.0f, kModifier),
        key("Key Right", "→", "", 6, 4, "Right", 1.0f, kModifier),
        key("Key OFF", "OFF", "", 0, 0, "Page Down", 1.0f, kAccent),
        key("Key ON", "ON", "", -1, 0, "F12", 1.0f, kAccent)},
       0.0f},
      {{key("Key Q", "BREAK", "Q", 0, 1, "Q"), key("Key W", "HALT", "W", 1, 1, "W"), key("Key E", "x²", "E", 2, 1, "E"),
        key("Key R", "x~t", "R", 3, 1, "R"), key("Key T", "HYP", "T", 4, 1, "T"), key("Key Y", "INCR", "Y", 5, 1, "Y"),
        key("Key U", "EXC", "U", 6, 1, "U"), key("Key I", "STO", "I", 7, 1, "I"), key("Key O", "RCL", "O", 5, 5, "O"),
        key("Key P", "INV", "P", 5, 6, "P"), key("Key CE", "CE", "", 7, 4, "End", 1.0f, kModifier),
        key("Key CLEAR", "CLEAR", "", 7, 6, "Delete", 1.0f, kModifier),
        key("Key 2nd", "2nd", "", 6, 6, "Left Shift, Right Shift", 1.0f, MatrixKey::kShift)},
       0.0f},
      {{key("Key A", "SIN", "A", 0, 2, "A"), key("Key S", "COS", "S", 1, 2, "S"), key("Key D", "TAN", "D", 2, 2, "D"),
        key("Key F", "LN", "F", 3, 2, "F"), key("Key G", "LOG", "G", 4, 2, "G"), key("Key H", "√x", "H", 5, 2, "H"),
        key("Key J", "y^x", "J", 6, 2, "J"), key("Key K", "1/x", "K", 7, 2, "K"), key("Key L", "π", "L", 6, 5, "L"),
        key("Key (", "(", "[", 7, 0, "["), key("Key )", ")", "]", 0, 5, "]"), key("Key EE", "EE", "{", 1, 0, ";"),
        key("Key /", "/", "", 0, 6, "Keypad /, /")},
       0.25f},
      {{key("Key Z", "I/O", "Z", 0, 3, "Z"), key("Key X", "FILES", "X", 1, 3, "X"),
        key("Key C", "STAT", "C", 2, 3, "C"), key("Key V", "CONV", "V", 3, 3, "V"), key("Key B", "NUM", "B", 4, 3, "B"),
        key("Key N", "FLAGS", "N", 5, 3, "N"), key("Key M", "TESTS", "M", 6, 3, "M"),
        key("Key ,", "FUNC", ",", 7, 3, ","), key("Key LIST", "LIST", ".", 7, 5, "\\"),
        key("Key 7", "7", "}", 5, 7, "7"), key("Key 8", "8", "<", 3, 7, "8"), key("Key 9", "9", ">", 3, 5, "9"),
        key("Key *", "*", "", 3, 6, "Keypad *")},
       0.5f},
      {{key("Key 4", "4", "", 6, 7, "4"), key("Key 5", "5", "%", 2, 7, "5"), key("Key 6", "6", "@", 2, 5, "6"),
        key("Key -", "-", "_", 2, 6, "Keypad -, -"), key("Key 1", "1", "#", 7, 7, "1"),
        key("Key 2", "2", ":", 1, 7, "2"), key("Key 3", "3", ";", 1, 5, "3"), key("Key +", "+", "&", 1, 6, "Keypad +"),
        key("Key 0", "0", "$", 4, 5, "0"), key("Key .", ".", "?", 4, 6, "."), key("Key +/-", "+/-", "!", 4, 7, "`"),
        key("Key =", "=", "~", 0, 7, "Return, Keypad Enter, =", 2.0f, kModifier)},
       0.0f},
  };
}

std::vector<MatrixRow> keyboard_rows(bool ti95) { return ti95 ? keyboard_rows_95() : keyboard_rows_74(); }

std::vector<std::uint8_t> rom_of(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The TI-74 needs its ROMs (") + id + "): see the firmware manager.");
  }
  return {data->begin(), data->end()};
}

} // namespace

class Ti74 final : public MachineBase, private OnScreenKeyboard, private SaveRam {
  using Cpu = devices::Tms7000<Ti74>;
  friend Cpu;

public:
  explicit Ti74(const CoreCreateParams& params)
      : MachineBase(is_95(params.sync_settings) ? "TI-95" : "TI-74", kClockHz, kFrameCycles),
        ti95_(is_95(params.sync_settings)), cpu_rom_(rom_of(params, ti95_ ? "ti74.cpu95" : "ti74.cpu", kCpuRomSize)),
        system_rom_(rom_of(params, ti95_ ? "ti74.system95" : "ti74.system", kSystemRomSize)),
        // the device's Tms7040 has the Exelvision's speech chip wired to it; the plain one has the same peripherals
        cpu_(*this, devices::Tms7000Variant::Tms7020, kCpuDivider), lcd_(kClockHz),
        keyboard_(controller_, keyboard_rows(ti95_)), on_key_(keyboard_.key_index("Key ON")),
        debug_(cpu_, [this](std::uint16_t address) { return address >= kRam ? read(address) : std::uint8_t{0xFF}; }) {
    lcd_.set_font(rom_of(params, "ti74.lcd_font", devices::Hd44780::kFontSize));
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(display_domain_);
    add_domain(text_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    const bool on = keyboard_.pressed(on_key_);
    if (on && !on_held_) { // ON starts the machine, whether it was off or not
      switch_on();
    }
    on_held_ = on;
    while (frame_cycle_ < kFrameCycles) {
      int cycles = 16;
      if (powered_ && !reset_held_) {
        cycles = cpu_.step() * kCpuDivider;
      }
      lcd_.advance(cycles);
      advance_clock(cycles);
    }
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("ti74", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      lcd_.sync_state(archive);
      cartridge_slot_.sync_state(archive);
      archive.sync("powered", powered_);
      archive.sync("page", page_);
      archive.sync("control", control_);
      archive.sync("columns", columns_);
      archive.sync("on_held", on_held_);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    lcd_.reset();
    cpu_.power_on();
    switch_on();
  }
  void reset_line() override { switch_on(); }
  void switch_on() {
    powered_ = true;
    page_ = 0;
    control_ = 0;
    columns_ = 0xFF;
    cpu_.reset();
    cpu_.set_input_line(devices::Tms7000Line::Int1, true); // the batteries are good
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address >= kCpuRom) {
      return cpu_rom_[address - kCpuRom];
    }
    if (address >= kSystemRom) {
      return address < kSystemRom + kSystemPage ? system_rom_[page_ * kSystemPage + (address - kSystemRom)]
                                                : std::uint8_t{0xFF};
    }
    if (address >= kCartridge) {
      const std::size_t at = address - kCartridge;
      return at < cartridge_.size() ? cartridge_[at] : std::uint8_t{0xFF};
    }
    if (address >= kRam) {
      return ram_[address - kRam];
    }
    if ((address & 0xFFFE) == kDisplay) {
      return lcd_.read((address & 1) != 0);
    }
    switch (address) {
    case kKeyColumns:
      return columns_;
    case kControl:
      return control_;
    case 0x010E: // the dock bus's data: nothing answers
      return 0xFF;
    case 0x010F:
      return 0;
    default:
      return 0xFF;
    }
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kCartridge) {
      return;
    }
    if (address >= kRam) {
      ram_[address - kRam] = value;
    } else if ((address & 0xFFFE) == kDisplay) {
      lcd_.write((address & 1) != 0, value);
    } else if (address == kKeyColumns) {
      columns_ = value;
    } else if (address == kControl) {
      control_ = value;
    }
  }
  // Port A reads the rows of the columns that port E has chosen.
  [[nodiscard]] std::uint8_t port_in(int port) {
    if (port != 0) {
      return 0xFF;
    }
    polled_ = true;
    std::uint32_t rows = 0;
    for (unsigned column = 0; column < 8; ++column) {
      if ((columns_ >> column & 1) != 0) {
        rows |= keyboard_.line(column);
      }
    }
    return static_cast<std::uint8_t>(rows);
  }
  void port_out(int port, std::uint8_t value) {
    debug_.port_write(static_cast<std::uint32_t>(port), value);
    if (port != 1) {
      return;
    }
    page_ = value & 3;
    if ((value & kPowerOn) == 0) {
      powered_ = false; // until ON
    }
  }
  void instruction_start(std::uint16_t pc, std::uint8_t /*sp*/, bool interrupt) { debug_.instruction(pc, interrupt); }
  void data_access(std::uint16_t address, bool write) { debug_.ram_access(address, write); }

  // ---- the display ----
  void fill(int x, int y, int width, int height, std::uint32_t colour) {
    for (int row = y; row < y + height; ++row) {
      std::fill_n(framebuffer_.begin() + static_cast<std::ptrdiff_t>(row) * kWidth + x, width, colour);
    }
  }
  // A character's dots at a place of the glass, `size` pixels each.
  void draw_place(int line, int position, int x, int y, int size, bool cursor_row) {
    constexpr int kRows = 8;
    constexpr int kLeft = devices::Hd44780::kCharacterWidth - 1;
    for (int row = 0; row < (cursor_row ? kRows : kRows - 1); ++row) {
      const std::uint8_t dots = lcd_.dots(line, position, row);
      const int down = y + (row == kRows - 1 ? row + 1 : row) * size; // the cursor's row is a little below
      for (int dot = 0; dot <= kLeft; ++dot) {
        fill(x + dot * size, down, size - 1, size - 1, (dots >> (kLeft - dot) & 1) != 0 ? kDotOn : kDotOff);
      }
    }
  }
  void draw() {
    constexpr int kRows = 8;
    constexpr int kLeft = devices::Hd44780::kCharacterWidth - 1;
    std::fill(framebuffer_.begin(), framebuffer_.end(), kGlass);
    std::array<std::uint8_t, kRows> marks{};
    for (int row = 0; row < kRows; ++row) {
      marks[static_cast<std::size_t>(row)] = lcd_.dots(1, 15, row); // the last place's dots are the indicators
    }
    const int span = kWidth - 2 * kMargin;
    if (ti95_) {
      // the menu's five words of three above, smaller; the line of sixteen below, in the middle
      constexpr int kSmall = 3;
      for (int position = 0; position < 15; ++position) {
        const int word = position / 3;
        draw_place(1, position, kMargin + span * word / 5 + 20 + (position % 3) * 6 * kSmall, kMargin, kSmall, false);
      }
      for (int position = 0; position < 16; ++position) {
        draw_place(0, position, kMargin + (kWidth - 2 * kMargin - 16 * 6 * kDot) / 2 + position * 6 * kDot,
                   kGlassTop + 14, kDot, true);
      }
    } else {
      for (int place = 0; place < kPlaces; ++place) {
        draw_place(place / 16, place % 16, kMargin + place * 6 * kDot, kGlassTop, kDot, true);
      }
    }
    // The indicators as bars: the TI-74's eight above (<, SHIFT, CTL, FN, I/O, UCL, LOW, >) and six below (BASIC,
    // CALC, DEG, RAD, GRAD, STAT); the TI-95's seventeen in one row below. Each is a dot of the last place.
    const auto mark = [&](int number) {
      return (marks[static_cast<std::size_t>(number / 10)] >> (kLeft - number % 10) & 1) != 0;
    };
    const auto bars = [&](std::span<const int> numbers, int y) {
      const int count = static_cast<int>(numbers.size());
      for (int index = 0; index < count; ++index) {
        fill(kMargin + span * index / count + 4, y, span / count - 8, kIndicatorHeight,
             mark(numbers[static_cast<std::size_t>(index)]) ? kDotOn : kDotOff);
      }
    };
    if (ti95_) {
      constexpr std::array<int, 17> kMarks{40, 43, 41, 44, 42, 12, 11, 10, 13, 14, 0, 1, 2, 70, 71, 3, 4};
      bars(kMarks, kHeight - kMargin - kIndicatorHeight);
    } else {
      constexpr std::array<int, 8> kAbove{10, 11, 12, 13, 14, 2, 3, 4};
      constexpr std::array<int, 6> kBelow{63, 64, 1, 62, 53, 54};
      bars(kAbove, kMargin);
      bars(kBelow, kHeight - kMargin - kIndicatorHeight);
    }
    for (std::size_t row = 0; row < marks.size(); ++row) {
      display_[row] = marks[row];
    }
    for (int place = 0; place < kPlaces; ++place) {
      text_[static_cast<std::size_t>(place)] = lcd_.character(place / 16, place % 16);
    }
  }

  void set_cartridge(std::span<const std::uint8_t> image, bool restored) {
    cartridge_.assign(image.begin(), image.end());
    if (!restored) {
      switch_on();
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cc40"}; }

  // ---- emu::SaveRam: what the batteries keep ----
  [[nodiscard]] std::string save_ram_name() const override { return ti95_ ? "TI-95" : "TI-74"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return {ram_.begin(), ram_.end()}; }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() != ram_.size()) {
      power_on();
      return;
    }
    std::ranges::copy(data, ram_.begin());
    switch_on(); // the ROM looks whether the memory is as it left it
  }

  const bool ti95_;
  std::vector<std::uint8_t> cpu_rom_;
  std::vector<std::uint8_t> system_rom_;
  std::vector<std::uint8_t> cartridge_;
  std::array<std::uint8_t, kRamSize> ram_{};
  Cpu cpu_;
  Tms7000Debug<Cpu> debug_;
  devices::Hd44780 lcd_;
  MatrixKeyboard keyboard_;
  SlotBay bay_;
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, kGlass);
  std::array<std::uint8_t, 8> display_{};    // the indicators' rows, for tests
  std::array<std::uint8_t, kPlaces> text_{}; // the characters, the first line's sixteen and then the second's
  const std::size_t on_key_;

  bool powered_ = true;
  std::uint8_t page_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t columns_ = 0xFF;
  bool on_held_ = false;

  ImageSlot cartridge_slot_{{"cartridge", "Cartridge", {"bin", "rom", "256"}, false},
                            [](std::span<const std::uint8_t> image, const std::string&) {
                              if (image.empty() || image.size() > kCartridgeSize) {
                                throw std::runtime_error("A TI-74 or TI-95 cartridge is 32K at the most.");
                              }
                            },
                            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                              set_cartridge(image, restored);
                            }};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain display_domain_{"Indicators", std::span(display_), false};
  ByteSpanDomain text_domain_{"Display", std::span(text_), false};
};

namespace {

class Ti74Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "Texas Instruments ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ti74",
                                "",
                                "TI-74 and TI-95",
                                "TI-74",
                                "hap, Vitrine contributors",
                                "Texas Instruments' pocket BASIC computer and its programmable calculator sister: "
                                "the CC-40's descendants.",
                                "Texas Instruments",
                                1985};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"ti74", "TI TMS70C46, 4 MHz", "liquid crystal: one line of 31 characters (HD44780)", "none", "8K",
         "cartridges"},
        {"ti95", "TI TMS70C46, 4 MHz", "liquid crystal: a line of 16 characters and five menu words (HD44780)", "none",
         "8K", "cartridges"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "ti74", {{"ti74", "TI-74 BASICALC"}, {"ti95", "TI-95 PROCALC"}});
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
        {"ti74.cpu",
         "TI-74: the processor's own ROM",
         true,
         {{"530e3de42f2e304c8f4805ad389f38a459ec4e33", kCpuRomSize, "C70009"}}},
        {"ti74.system",
         "TI-74: system ROM",
         true,
         {{"ba333959bd047ac18f461066816c4d56fe73de85", kSystemRomSize, "HN61256PC93"},
          {"04a1e694a49d50602e45a7834846de4d9f7d587d", kSystemRomSize, "HN61256PD12"}}},
        {"ti74.cpu95",
         "TI-95: the processor's own ROM",
         false,
         {{"3ff41946d014f72220a88803023b6a06d5086ce4", kCpuRomSize, "C70011"}}},
        {"ti74.system95",
         "TI-95: system ROM",
         false,
         {{"c653f08590dbc28241a9f5a6c2541641bdb0208b", kSystemRomSize, "HN61256PC95"}}},
        {"ti74.lcd_font",
         "HD44780 character generator",
         true,
         {{"65cf075a988cdcbb316b9afdd0529b374a1a65ec", devices::Hd44780::kFontSize, "hd44780_a00.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto keys = MatrixKeyboard::bindings(keyboard_rows(false));
    for (const auto& [control, host] : MatrixKeyboard::bindings(keyboard_rows(true))) {
      keys.emplace(control, host);
    }
    return keys;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Ti74>(params); }
};

} // namespace

const emu::CoreFactory& ti74_factory() {
  static const Ti74Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
