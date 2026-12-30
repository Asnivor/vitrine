// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Input/ (StandardKeyboard.cs,
//               KempstonJoystick.cs, CursorJoystick.cs, SinclairJoystick1.cs, SinclairJoystick2.cs, NullJoystick.cs)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::zx {

enum class JoystickType { Null, Kempston, SinclairLeft, SinclairRight, Cursor, Fuller, TimexLeft, TimexRight };

// The 40-key matrix in its eight half-rows. Key names are ZXHawk's control names.
class Keyboard {
public:
  static constexpr std::array<std::string_view, 40> kMatrix = {
      "Key Caps Shift", "Key Z",            "Key X", "Key C", "Key V", "Key A",      "Key S", "Key D", "Key F", "Key G",
      "Key Q",          "Key W",            "Key E", "Key R", "Key T", "Key 1",      "Key 2", "Key 3", "Key 4", "Key 5",
      "Key 0",          "Key 9",            "Key 8", "Key 7", "Key 6", "Key P",      "Key O", "Key I", "Key U", "Key Y",
      "Key Return",     "Key L",            "Key K", "Key J", "Key H", "Key Space",  "Key Symbol Shift", "Key M", "Key N", "Key B",
  };

  // A matrix key by its index in kMatrix.
  void set_key(int index, bool pressed) {
    const int line = index / 5;
    const int mask = 1 << (index % 5);
    key_line_[static_cast<std::size_t>(line)] = pressed ? (key_line_[static_cast<std::size_t>(line)] & ~mask)
                                                        : (key_line_[static_cast<std::size_t>(line)] | mask);
  }
  [[nodiscard]] bool key(int index) const {
    return (key_line_[static_cast<std::size_t>(index / 5)] & (1 << (index % 5))) == 0;
  }
  [[nodiscard]] static int matrix_index(std::string_view name) {
    for (std::size_t i = 0; i < kMatrix.size(); ++i) {
      if (kMatrix[i] == name) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }
  // The keys of later keyboards that are two keys at once (a shift plus one). Only presses act: a
  // release leaves the matrix to the next poll of the keys themselves (ZXHawk). ZXHawk declares the
  // 128's extra keys (BREAK, EDIT, GRAPH...) but handles only DELETE and the cursors; the rest are
  // wired here as the 128 and +2 keyboards wire them.
  void press_extended(std::string_view name) {
    auto clear = [&](int line, int mask) { key_line_[static_cast<std::size_t>(line)] &= ~mask; };
    constexpr int kCaps = 0, kSym = 7;
    struct Combo {
      std::string_view name;
      int shift_line, shift_mask, line, mask;
    };
    static constexpr Combo kCombos[] = {
        {"Key Break", kCaps, 0x01, 7, 0x01},        // CAPS + SPACE
        {"Key Edit", kCaps, 0x01, 3, 0x01},         // CAPS + 1
        {"Key Caps Lock", kCaps, 0x01, 3, 0x02},    // CAPS + 2
        {"Key True Video", kCaps, 0x01, 3, 0x04},   // CAPS + 3
        {"Key Inv Video", kCaps, 0x01, 3, 0x08},    // CAPS + 4
        {"Key Graph", kCaps, 0x01, 4, 0x02},        // CAPS + 9
        {"Key Extend Mode", kCaps, 0x01, kSym, 0x02},  // CAPS + SYMBOL
        {"Key Period", kSym, 0x02, 7, 0x04},        // SYMBOL + M
        {"Key Comma", kSym, 0x02, 7, 0x08},         // SYMBOL + N
        {"Key Semi-Colon", kSym, 0x02, 5, 0x02},    // SYMBOL + O
        {"Key Quote", kSym, 0x02, 5, 0x01},         // SYMBOL + P
    };
    for (const auto& c : kCombos) {
      if (name == c.name) {
        clear(c.shift_line, c.shift_mask);
        clear(c.line, c.mask);
        return;
      }
    }
    if (name == "Key Delete") {
      clear(0, 0x01);
      clear(4, 0x01);
    } else if (name == "Key Left Cursor") {
      clear(0, 0x01);
      clear(3, 0x10);
    } else if (name == "Key Right Cursor") {
      clear(0, 0x01);
      clear(4, 0x04);
    } else if (name == "Key Up Cursor") {
      clear(0, 0x01);
      clear(4, 0x08);
    } else if (name == "Key Down Cursor") {
      clear(0, 0x01);
      clear(4, 0x10);
    }
  }

  // Port &FE with A0 low: each high-address bit low selects a half-row; bits 0-4, with 5 and 7 set.
  bool read_port(std::uint16_t port, int& result) const {
    if ((port & 0x0001) != 0) {
      return false;
    }
    for (int line = 0; line < 8; ++line) {
      if ((port & (0x100 << line)) == 0) {
        result &= key_line_[static_cast<std::size_t>(line)];
      }
    }
    result &= 0x1F;
    result |= 0xA0;
    return true;
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Keyboard", 1, [&] { ar.sync_array("key_line", std::span(key_line_)); });
  }

private:
  std::array<int, 8> key_line_{255, 255, 255, 255, 255, 255, 255, 255};
};

// A joystick: Kempston, Fuller and Timex (the 2068s' two ports) have their own ports; Sinclair and Cursor joysticks
// press keyboard keys.
class Joystick {
public:
  // The Fuller Box's port &7F, as Fuse has it: up, down, left, right, fire on bits 0, 1, 2, 3, 7, active low (in the
  // keyboard joysticks' button order: left, right, down, up, fire). The Timex 2068s' ports use the same bits.
  static constexpr std::array<int, 5> kFullerMask{0x04, 0x08, 0x02, 0x01, 0x80};

  Joystick(JoystickType type, int player) : type_(type) {
    if (type == JoystickType::Null) {
      return;
    }
    const std::string p = "P" + std::to_string(player);
    // Kempston's bit order is right, left, down, up, fire; the keyboard ones list left first.
    if (type == JoystickType::Kempston) {
      buttons_ = {p + " Right", p + " Left", p + " Down", p + " Up", p + " Button"};
    } else {
      buttons_ = {p + " Left", p + " Right", p + " Down", p + " Up", p + " Button"};
    }
    switch (type) {
    case JoystickType::Cursor: keys_ = {"Key 5", "Key 8", "Key 6", "Key 7", "Key 0"}; break;
    case JoystickType::SinclairLeft: keys_ = {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5"}; break;
    case JoystickType::SinclairRight: keys_ = {"Key 6", "Key 7", "Key 8", "Key 9", "Key 0"}; break;
    default: break;
    }
  }

  [[nodiscard]] JoystickType type() const { return type_; }
  [[nodiscard]] bool fuller_bits() const {
    return type_ == JoystickType::Fuller || type_ == JoystickType::TimexLeft || type_ == JoystickType::TimexRight;
  }
  [[nodiscard]] const std::vector<std::string>& buttons() const { return buttons_; }
  [[nodiscard]] int line() const { return line_; }

  [[nodiscard]] bool get(std::size_t button, const Keyboard& kb) const {
    if (type_ == JoystickType::Kempston) {
      return (line_ & (1 << button)) != 0;
    }
    if (fuller_bits()) {
      return (line_ & kFullerMask[button]) != 0;
    }
    return kb.key(Keyboard::matrix_index(keys_[button]));
  }
  void set(std::size_t button, bool pressed, Keyboard& kb) {
    if (type_ == JoystickType::Kempston) {
      line_ = pressed ? (line_ | (1 << button)) : (line_ & ~(1 << button));
      return;
    }
    if (fuller_bits()) {
      line_ = pressed ? (line_ | kFullerMask[button]) : (line_ & ~kFullerMask[button]);
      return;
    }
    // Keyboard joysticks press their key; a release only lets go of a key the keyboard isn't
    // holding (ZXHawk's logic, which in practice means a release never lifts the key: the key
    // poll that follows decides).
    const int k = Keyboard::matrix_index(keys_[button]);
    if (pressed) {
      kb.set_key(k, true);
    } else if (!kb.key(k)) {
      kb.set_key(k, false);
    }
  }

  void sync_state(emu::StateArchive& ar, int index) {
    ar.section("Joystick" + std::to_string(index), 1, [&] { ar.sync("line", line_); });
  }

private:
  JoystickType type_;
  std::vector<std::string> buttons_;
  std::vector<std::string> keys_;
  int line_ = 0;  // Kempston: bits 0-4; Fuller and Timex: their bits, set while pressed (the port reads them inverted)
};

} // namespace vitrine::cores::zx
