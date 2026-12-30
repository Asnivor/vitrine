// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0
//               src/devices/bus/abckb/abc800kb.cpp, abc77.cpp (the matrices, the processors' wiring and clocks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The rows and legends are those of photographs of the ABC 800 and of the ABC 77.

#include "cores/abc800/keyboard.h"

#include <array>
#include <utility>

namespace vitrine::cores::abc800 {
namespace {

constexpr std::int64_t kCrystal800 = 5'990'400;
constexpr std::int64_t kCrystal77 = 4'608'000;
constexpr int kClocksPerMachineCycle = 15;
constexpr int kHalfPeriod800 = 20;
constexpr int kHalfPeriod77 = 16;
constexpr int kRows = 12;

// The ABC 800's port 2
constexpr std::uint8_t kData800 = 0x10;
constexpr std::uint8_t kKeyDown800 = 0x20;
constexpr std::uint8_t kStrobe800 = 0x40;
// The ABC 77's
constexpr std::uint8_t kBeep77 = 0x10;
constexpr std::uint8_t kData77 = 0x20;
constexpr std::uint8_t kKeyDown77 = 0x40;

// A character is a start bit, eight bits and a stop bit, each of sixteen clocks.
constexpr int kClocksPerBit = 16;
constexpr int kCharacterBits = 10;
constexpr int kStopBit = kCharacterBits - 1;
constexpr std::uint16_t kStopMask = 1U << kStopBit;

// The ABC 77's NE556, with 2.7K, 15K and 22 nF: 0.693 * (R1 + 2 * R2) * C a period, high for R1 + R2 of it.
constexpr std::int64_t kBeepPeriodNanoseconds = 498'544;
constexpr std::int64_t kBeepHighNanoseconds = 269'854;
constexpr std::int64_t kNanoseconds = 1'000'000'000;

struct Contact {
  int line;
  int bit;
};

// Where a key is in the ABC 800's matrix and in the ABC 77's (line -1: it has no such key).
struct Place {
  Contact abc800;
  Contact abc77;
};

constexpr Contact kNowhere{-1, 0};
constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> rows(Keyboard::Kind kind) {
  const auto key = [kind](Place place, const char* control, const char* label, const char* shifted, const char* host,
                          float width = 1.0f, std::uint8_t look = kPlain) {
    const Contact contact = kind == Keyboard::Kind::Abc800 ? place.abc800 : place.abc77;
    if (contact.line < 0) {
      return gap(width);
    }
    return MatrixKey{control, label, shifted, "", contact.line, contact.bit, host, width, look};
  };
  const auto pad = [&key](Place place, const char* control, const char* label, const char* host, float width = 1.0f) {
    return key(place, control, label, "", host, width);
  };
  const auto orange = [&key](Place place, const char* control, const char* label, const char* host,
                             float width = 1.0f) { return key(place, control, label, "", host, width, kModifier); };
  constexpr float kBetween = 0.5f;
  return {{{gap(1.0f),
            key({{0, 0}, {8, 1}}, "Key 1", "1", "!", "1"),
            key({{1, 0}, {8, 0}}, "Key 2", "2", "\"", "2"),
            key({{2, 0}, {7, 1}}, "Key 3", "3", "#", "3"),
            key({{3, 0}, {7, 0}}, "Key 4", "4", "¤", "4"),
            key({{4, 0}, {6, 1}}, "Key 5", "5", "%", "5"),
            key({{5, 0}, {6, 0}}, "Key 6", "6", "&", "6"),
            key({{6, 0}, {5, 1}}, "Key 7", "7", "/", "7"),
            key({{7, 0}, {5, 0}}, "Key 8", "8", "(", "8"),
            key({{8, 0}, {4, 1}}, "Key 9", "9", ")", "9"),
            key({{9, 0}, {4, 0}}, "Key 0", "0", "=", "0"),
            key({{10, 0}, {3, 1}}, "Key +", "+", "?", "="),
            key({{9, 4}, {3, 0}}, "Key É", "É", "", "`"),
            key({{8, 4}, {2, 1}}, "Key <", "<", ">", "\\"),
            gap(1.25f),
            gap(kBetween),
            orange({{7, 4}, {11, 0}}, "Key PF1", "PF1", "Alt+1"),
            orange({{6, 4}, {11, 1}}, "Key PF2", "PF2", "Alt+2"),
            gap(kBetween),
            pad({{5, 4}, {10, 0}}, "Key Keypad 7", "7", "Keypad 7"),
            pad({{4, 4}, {10, 1}}, "Key Keypad 8", "8", "Keypad 8"),
            pad({{3, 4}, {9, 0}}, "Key Keypad 9", "9", "Keypad 9"),
            orange({kNowhere, {9, 1}}, "Key Keypad +", "+", "Keypad Plus")}},
          {{orange({{0, 1}, {0, 4}}, "Key Caps Lock", "CAPS LOCK", "CapsLock", 1.5f),
            key({{1, 1}, {8, 2}}, "Key Q", "Q", "", "Q"),
            key({{2, 1}, {8, 3}}, "Key W", "W", "", "W"),
            key({{3, 1}, {7, 2}}, "Key E", "E", "", "E"),
            key({{4, 1}, {7, 3}}, "Key R", "R", "", "R"),
            key({{5, 1}, {6, 2}}, "Key T", "T", "", "T"),
            key({{6, 1}, {6, 3}}, "Key Y", "Y", "", "Y"),
            key({{7, 1}, {5, 2}}, "Key U", "U", "", "U"),
            key({{8, 1}, {5, 3}}, "Key I", "I", "", "I"),
            key({{9, 1}, {4, 2}}, "Key O", "O", "", "O"),
            key({{10, 1}, {4, 3}}, "Key P", "P", "", "P"),
            key({{9, 5}, {3, 2}}, "Key Å", "Å", "", "["),
            key({{8, 5}, {3, 3}}, "Key Ü", "Ü", "", "]"),
            orange({{7, 5}, {2, 2}}, "Key Return", "RETURN", "Return", 1.75f),
            gap(kBetween),
            orange({{6, 5}, {11, 2}}, "Key PF3", "PF3", "Alt+3"),
            orange({{5, 5}, {11, 3}}, "Key PF4", "PF4", "Alt+4"),
            gap(kBetween),
            pad({{4, 5}, {10, 2}}, "Key Keypad 4", "4", "Keypad 4"),
            pad({{3, 5}, {10, 3}}, "Key Keypad 5", "5", "Keypad 5"),
            pad({{2, 5}, {9, 2}}, "Key Keypad 6", "6", "Keypad 6"),
            orange({{1, 4}, {9, 3}}, "Key Keypad -", "-", "Keypad -")}},
          {{key({{0, 2}, {0, 5}}, "Key Ctrl", "CTRL", "", "Left Ctrl, Right Ctrl", 1.75f, kShift),
            key({{1, 2}, {8, 4}}, "Key A", "A", "", "A"),
            key({{2, 2}, {8, 5}}, "Key S", "S", "", "S"),
            key({{3, 2}, {7, 4}}, "Key D", "D", "", "D"),
            key({{4, 2}, {7, 5}}, "Key F", "F", "", "F"),
            key({{5, 2}, {6, 4}}, "Key G", "G", "", "G"),
            key({{6, 2}, {6, 5}}, "Key H", "H", "", "H"),
            key({{7, 2}, {5, 4}}, "Key J", "J", "", "J"),
            key({{8, 2}, {5, 5}}, "Key K", "K", "", "K"),
            key({{9, 2}, {4, 4}}, "Key L", "L", "", "L"),
            key({{10, 2}, {4, 5}}, "Key Ö", "Ö", "", ";"),
            key({{9, 6}, {3, 4}}, "Key Ä", "Ä", "", "'"),
            key({{8, 6}, {3, 5}}, "Key '", "'", "*", "Delete"),
            orange({{7, 6}, {2, 4}}, "Key Left", "←", "Left, Backspace", 1.5f),
            gap(kBetween),
            orange({{6, 6}, {11, 4}}, "Key PF5", "PF5", "Alt+5"),
            orange({{5, 6}, {11, 5}}, "Key PF6", "PF6", "Alt+6"),
            gap(kBetween),
            pad({{4, 6}, {10, 4}}, "Key Keypad 1", "1", "Keypad 1"),
            pad({{3, 6}, {10, 5}}, "Key Keypad 2", "2", "Keypad 2"),
            pad({{2, 6}, {9, 4}}, "Key Keypad 3", "3", "Keypad 3"),
            orange({{1, 5}, {9, 5}}, "Key Keypad Return", "RETURN", "Keypad Enter")}},
          {{key({{0, 3}, {0, 7}}, "Key Shift", "SHIFT", "", "Left Shift", 2.25f, kShift),
            key({{1, 3}, {8, 6}}, "Key Z", "Z", "", "Z"), key({{2, 3}, {8, 7}}, "Key X", "X", "", "X"),
            key({{3, 3}, {7, 6}}, "Key C", "C", "", "C"), key({{4, 3}, {7, 7}}, "Key V", "V", "", "V"),
            key({{5, 3}, {6, 6}}, "Key B", "B", "", "B"), key({{6, 3}, {6, 7}}, "Key N", "N", "", "N"),
            key({{7, 3}, {5, 6}}, "Key M", "M", "", "M"), key({{8, 3}, {5, 7}}, "Key ,", ",", ";", ","),
            key({{9, 3}, {4, 6}}, "Key .", ".", ":", "."), key({{10, 3}, {4, 7}}, "Key -", "-", "_", "-, /"),
            key({{9, 7}, {0, 6}}, "Key Right Shift", "SHIFT", "", "Right Shift", 1.5f, kShift),
            orange({{8, 7}, {2, 7}}, "Key Right", "→", "Right, Tab", 1.5f), gap(kBetween),
            orange({{7, 7}, {11, 6}}, "Key PF7", "PF7", "Alt+7"), orange({{6, 7}, {11, 7}}, "Key PF8", "PF8", "Alt+8"),
            gap(kBetween), pad({{5, 7}, {10, 6}}, "Key Keypad 0", "0", "Keypad 0", 2.0f),
            pad({{4, 7}, {9, 7}}, "Key Keypad .", ".", "Keypad .")}},
          {{gap(3.25f), key({{3, 7}, {3, 7}}, "Key Space", "", "", "Space", 8.5f), gap(11.25f)}}};
}

} // namespace

Keyboard::Keyboard(emu::ControllerDefinition& controller, Kind kind, std::vector<std::uint8_t> rom,
                   std::int64_t clock_hz)
    : kind_(kind), matrix_(controller, rows(kind)), rom_(std::move(rom)), clock_hz_(clock_hz),
      crystal_hz_(kind == Kind::Abc800 ? kCrystal800 : kCrystal77),
      half_period_(kind == Kind::Abc800 ? kHalfPeriod800 : kHalfPeriod77), cpu_(Link{this}, rom_) {}

std::map<std::string, std::string> Keyboard::bindings() { return MatrixKeyboard::bindings(rows(Kind::Abc77)); }

void Keyboard::power_on() {
  credit_ = 0;
  port_1_ = 0xFF;
  port_2_ = 0xFF;
  strobe_ = true;
  row_ = 0;
  key_down_line_ = true;
  from_keyboard_line_ = true;
  receive_shift_ = 0;
  character_ = 0;
  serial_cycle_ = 0;
  serial_clock_ = false;
  clocks_ = 0;
  receive_clocks_ = -1;
  received_ = false;
  transmit_shift_ = 0;
  transmit_clocks_ = 0;
  to_keyboard_line_ = true;
  beep_since_ = -1;
  cpu_.reset();
}

void Keyboard::run_to(std::int64_t now) {
  credit_ += (now - time_) * crystal_hz_;
  time_ = now;
  while (credit_ > 0) {
    const int cycles = cpu_.step();
    credit_ -= cycles * kClocksPerMachineCycle * clock_hz_;
    serial_cycles(cycles);
  }
}

// ---- the processor's ports ----

std::uint8_t Keyboard::read_port(int port) const {
  if (port != 1 || !strobe_ || row_ >= kRows) {
    return 0xFF;
  }
  return static_cast<std::uint8_t>(~matrix_.line(static_cast<std::size_t>(row_)) & 0xFF);
}

void Keyboard::write_port(int port, std::uint8_t value) {
  if (port == 1) {
    port_1_ = value;
    latch_row();
    return;
  }
  port_2_ = value;
  if (kind_ == Kind::Abc800) {
    strobe_ = (value & kStrobe800) != 0;
    from_keyboard_line_ = (value & kData800) == 0;
    key_down_line_ = (value & kKeyDown800) == 0;
  } else {
    from_keyboard_line_ = (value & kData77) != 0;
    key_down_line_ = (value & kKeyDown77) != 0;
    if ((value & kBeep77) == 0) {
      beep_since_ = -1;
    } else if (beep_since_ < 0) {
      beep_since_ = time_;
    }
  }
  latch_row();
}

void Keyboard::write_strobe(bool level) {
  if (kind_ == Kind::Abc77) {
    strobe_ = level;
    latch_row();
  }
}

// The row's latch is open while its strobe is low.
void Keyboard::latch_row() {
  if (!strobe_) {
    row_ = (kind_ == Kind::Abc800 ? port_1_ : port_2_) & 0x0F;
  }
}

bool Keyboard::speaker(std::int64_t now) const {
  if (beep_since_ < 0) {
    return false;
  }
  const std::int64_t elapsed = (now - beep_since_) * (kNanoseconds / 1000) / (clock_hz_ / 1000);
  return elapsed % kBeepPeriodNanoseconds < kBeepHighNanoseconds;
}

// ---- the serial line ----

void Keyboard::serial_cycles(int cycles) {
  serial_cycle_ += cycles;
  while (serial_cycle_ >= half_period_) {
    serial_cycle_ -= half_period_;
    serial_clock_ = !serial_clock_;
    if (serial_clock_) {
      serial_edge();
    }
  }
}

void Keyboard::serial_edge() {
  ++clocks_;
  receive_bit();
  transmit_bit();
}

void Keyboard::receive_bit() {
  if (receive_clocks_ < 0) {
    if (from_keyboard_line_) {
      return;
    }
    receive_clocks_ = 0;
    receive_shift_ = 0;
  }
  ++receive_clocks_;
  if (receive_clocks_ % kClocksPerBit != kClocksPerBit / 2) {
    return;
  }
  const int bit = receive_clocks_ / kClocksPerBit;
  if (from_keyboard_line_) {
    receive_shift_ = static_cast<std::uint16_t>(receive_shift_ | (1U << bit));
  }
  if (bit == 0 && from_keyboard_line_) {
    receive_clocks_ = -1; // no start bit after all
  } else if (bit == kStopBit) {
    receive_clocks_ = -1;
    if ((receive_shift_ & kStopMask) != 0) {
      received_ = true;
      character_ = static_cast<std::uint8_t>((receive_shift_ >> 1) & 0xFF);
    }
  }
}

void Keyboard::transmit_bit() {
  if (transmit_shift_ == 0) {
    return;
  }
  if (transmit_clocks_ == 0) {
    to_keyboard_line_ = (transmit_shift_ & 1) != 0;
    transmit_shift_ = static_cast<std::uint16_t>(transmit_shift_ >> 1);
  }
  transmit_clocks_ = (transmit_clocks_ + 1) % kClocksPerBit;
}

std::optional<std::uint8_t> Keyboard::take_character() {
  if (!received_) {
    return std::nullopt;
  }
  received_ = false;
  return character_;
}

int Keyboard::take_clocks() {
  const int clocks = clocks_;
  clocks_ = 0;
  return clocks;
}

void Keyboard::send(std::uint8_t character) {
  transmit_shift_ = static_cast<std::uint16_t>((character << 1) | kStopMask);
  transmit_clocks_ = 0;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("time", time_);
    archive.sync("credit", credit_);
    archive.sync("port_1", port_1_);
    archive.sync("port_2", port_2_);
    archive.sync("strobe", strobe_);
    archive.sync("row", row_);
    archive.sync("key_down_line", key_down_line_);
    archive.sync("from_keyboard_line", from_keyboard_line_);
    archive.sync("to_keyboard_line", to_keyboard_line_);
    archive.sync("serial_cycle", serial_cycle_);
    archive.sync("serial_clock", serial_clock_);
    archive.sync("clocks", clocks_);
    archive.sync("receive_clocks", receive_clocks_);
    archive.sync("receive_shift", receive_shift_);
    archive.sync("received", received_);
    archive.sync("character", character_);
    archive.sync("transmit_clocks", transmit_clocks_);
    archive.sync("transmit_shift", transmit_shift_);
    archive.sync("beep_since", beep_since_);
  });
}

} // namespace vitrine::cores::abc800
