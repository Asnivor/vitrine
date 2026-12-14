// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/thomson/machine.h"

namespace vitrine::cores::thomson {

// The key names are shared by the controller and the key caps. A contact is numbered
// by its position on the PIA matrix, independently of its position on the keyboard.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, Model model);
  void sample(const emu::InputFrame& input, Machine& machine) const;
  std::vector<emu::KeyboardRow> layout() const;
  static std::map<std::string, std::string> bindings();

private:
  std::size_t mouse_x_ = 0, mouse_y_ = 0, mouse_left_ = 0, mouse_right_ = 0;
  Model model_;
  std::array<int, 80> contacts_{};
  std::array<std::size_t, 12> sticks_{};
  std::size_t pen_x_, pen_y_, pen_button_;
};

} // namespace vitrine::cores::thomson
