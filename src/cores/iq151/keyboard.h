// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::iq151 {

// The keyboard: 64 contacts between ports A and B of the PPI, either of which can drive the other, and six keys with
// lines of their own.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // What port A reads while port B drives this, and the other way round.
  [[nodiscard]] std::uint8_t port_a(std::uint8_t port_b) const;
  [[nodiscard]] std::uint8_t port_b(std::uint8_t port_a) const;
  // SH, CTRL, FA and FB on the upper half of port C, low when down.
  [[nodiscard]] std::uint8_t modifiers() const;
  // BR, which has an interrupt input to itself.
  [[nodiscard]] bool break_down() const { return matrix_.pressed(break_key_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
  std::size_t break_key_;
};

} // namespace vitrine::cores::iq151
