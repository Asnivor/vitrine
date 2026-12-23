// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::orion128 {

enum class KeyboardKind {
  Rk,     // the Radio-86RK's: 64 keys, and three shifts with wires of their own
  Ms7007, // the Elektronika MS 7007, a factory-made keyboard, on eleven columns
};

// The Orion-128's keyboard, behind its first PPI: port A drives eight columns low, port B reads eight rows, and the
// top three pins of port C read three more, which on the Radio-86RK's keyboard are the shifts whatever the column.
class Keyboard {
public:
  static constexpr std::uint8_t kPortCKeys = 0xE0;

  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // As read, low for a key down, with these columns driven low.
  [[nodiscard]] std::uint8_t port_b(std::uint8_t columns_driven) const;
  [[nodiscard]] std::uint8_t port_c(std::uint8_t columns_driven) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  KeyboardKind kind_;
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::orion128
