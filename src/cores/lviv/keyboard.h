// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::lviv {

// The keyboard: eight lines of eight contacts and four lines of four, on the second PPI. A line driven low pulls down
// the inputs of its closed contacts.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // The eight inputs of the main lines with these lines driven (low bits), and the four of the others.
  [[nodiscard]] std::uint8_t main_inputs(std::uint8_t driven) const;
  [[nodiscard]] std::uint8_t function_inputs(std::uint8_t driven) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::lviv
