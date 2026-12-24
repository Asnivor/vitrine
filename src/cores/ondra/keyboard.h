// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::ondra {

// The 37 keys and the joystick, read as ten lines of five contacts that are low when closed. The digits and most signs
// are on the letters' keys, with one of three shifts.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input);
  // The five contacts of a line, a set bit for an open one.
  [[nodiscard]] std::uint8_t line(std::size_t index) const;
  // The button on the case that interrupts whatever runs.
  [[nodiscard]] bool interrupt_down() const { return interrupt_down_; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
  std::array<std::size_t, 5> joystick_buttons_{};
  std::size_t interrupt_button_ = 0;
  std::uint8_t joystick_ = 0;
  bool interrupt_down_ = false;
};

} // namespace vitrine::cores::ondra
