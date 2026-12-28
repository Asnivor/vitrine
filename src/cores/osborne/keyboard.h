// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/osborne/osborne1.cpp (BSD-3-Clause, copyright-holders Wilbert Pol and Vas Crabb)

#pragma once

#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::osborne {

// The keyboard's matrix: keys[line][bit], where line n is read with its bit set and a key pulls its own bit low.
struct Matrix {
  std::array<std::array<const char*, 8>, 8> keys;
  std::size_t lock_line;
  std::size_t lock_bit;
};
inline constexpr Matrix kMatrix = {{{
    {"Key Esc", "Key Tab", "Key Ctrl", nullptr, "Key Shift", "Key Return", "Key Apostrophe", "Key Left Bracket"},
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8"},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I"},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K"},
    {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma"},
    {"Key Up", "Key Left", "Key 0", "Key Space", "Key Period", "Key P", "Key O", "Key 9"},
    {"Key Right", "Key Down", "Key Minus", "Key Slash", "Key Semicolon", "Key Backslash", "Key L", "Key Equals"},
    {nullptr, nullptr, nullptr, "Key Alpha Lock", nullptr, nullptr, nullptr, nullptr},
}}, 7, 3};
// The Vixen's has three keys more, and its lock elsewhere.
inline constexpr Matrix kVixenMatrix = {{{
    {"Key Esc", "Key Tab", "Key Ctrl", "Key Alpha Lock", "Key Shift", "Key Return", "Key Apostrophe",
     "Key Left Bracket"},
    {"Key 1", "Key 2", "Key 3", "Key 4", "Key 5", "Key 6", "Key 7", "Key 8"},
    {"Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I"},
    {"Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K"},
    {"Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M", "Key Comma"},
    {"Key Up", "Key Left", "Key 0", "Key Space", "Key Period", "Key P", "Key O", "Key 9"},
    {"Key Right", "Key Down", "Key Minus", "Key Slash", "Key Semicolon", "Key Backslash", "Key L", "Key Equals"},
    {"Key Del", "Key Left Brace", nullptr, nullptr, nullptr, nullptr, nullptr, "Key Func"},
}}, 0, 3};

// The matrix as the CPU reads it. ALPHA LOCK stays down until it is pressed again.
class Keyboard {
public:
  explicit Keyboard(const Matrix& matrix = kMatrix) : layout_(matrix) {}
  void add_buttons(emu::ControllerDefinition& controller);
  void press(const emu::InputFrame& input);
  // The lines whose bits are set, together: a key that is down reads low.
  [[nodiscard]] std::uint8_t read(int lines) const;
  [[nodiscard]] std::vector<std::string> lit() const;
  void sync_state(emu::StateArchive& ar);

private:
  const Matrix& layout_;
  std::array<std::array<int, 8>, 8> buttons_{}; // -1: no key there
  std::array<std::uint8_t, 8> matrix_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  bool lock_ = false;
  bool lock_held_ = false;
};

// The keyboard as it looks, for the on-screen keyboard.
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();
[[nodiscard]] std::vector<emu::KeyboardRow> vixen_keyboard_rows();

} // namespace vitrine::cores::osborne
