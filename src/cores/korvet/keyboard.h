// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::korvet {

// The Korvet's keyboard: eleven lines of eight contacts, read as memory. Address bit 8 chooses the main keys' eight
// lines or the keypad's and function keys' three, and each of the low eight bits puts one line on the bus.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // High for a key down on any of the lines addressed.
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::korvet
