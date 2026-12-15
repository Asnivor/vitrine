// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::mz {

// LS145 row selection on PA0-3, active-low contacts on PB0-7.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, const std::string& model);
  void sample(const emu::InputFrame& input);
  int row(int index) const { return index < 10 ? rows_[index] : 0xff; }
  std::uint8_t stick(int player) const { return pins_[player]; }
  int joystick() const { return joystick_; }
  std::vector<emu::KeyboardRow> layout() const;
  static std::map<std::string, std::string> bindings();

private:
  bool japanese_;
  std::array<std::uint8_t, 2> pins_{};
  bool grid_;
  bool colour_;
  std::array<int, 80> buttons_{};
  std::array<int, 10> rows_{};
  std::array<std::size_t, 12> sticks_{};
  int joystick_ = 0;
};

} // namespace vitrine::cores::mz
