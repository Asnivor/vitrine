// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::kc87 {

// The keyboard and the joysticks hang between the two ports of a PIO: eight columns on port A, eight rows on port B,
// a contact joining one of each. The operating system drives either side and reads the other.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);

  // The levels on one side's lines, given those the PIO drives on both (an input's line floats high).
  [[nodiscard]] std::uint8_t columns(std::uint8_t driven_columns, std::uint8_t driven_rows) const;
  [[nodiscard]] std::uint8_t rows(std::uint8_t driven_columns, std::uint8_t driven_rows) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kLines = 8;
  static constexpr std::size_t kSticks = 2;
  static constexpr std::size_t kContacts = 5;

  MatrixKeyboard keys_;
  std::array<std::array<std::size_t, kContacts>, kSticks> stick_buttons_{};
  std::array<std::uint8_t, kLines> closed_{}; // by row: a set bit for each column joined to it
};

} // namespace vitrine::cores::kc87
