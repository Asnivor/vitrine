// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::ut88 {

// The Micro-80's keyboard, which the UT-88 took over: eight lines of seven contacts, driven low by the PPI's port A
// and read at port B, and three shifts of their own at port C.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // The seven contacts' inputs with these lines driven (low bits). Bit 7 is left high.
  [[nodiscard]] std::uint8_t inputs(std::uint8_t driven) const;
  // Port C's lower bits: the shifts, low while held.
  [[nodiscard]] std::uint8_t shifts() const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

// The UT-88's first module has sixteen keys for hexadecimal digits and one to step back, which two PROMs turn into a
// byte.
class HexKeypad {
public:
  explicit HexKeypad(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // The byte at the keypad's port: the digit, 10h for the 0, 80h for the step back and 0 with no key down.
  [[nodiscard]] std::uint8_t code() const;

  // The keys, with the board's reset button beside them.
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::ut88
