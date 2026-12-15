// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::mz80b {

// Active-low contacts sampled once per frame. PIO PA selects one row or all of them.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool japanese);
  void sample(const emu::InputFrame& input);
  std::uint8_t read(int select) const;
  std::vector<emu::KeyboardRow> layout() const;
  static std::map<std::string, std::string> bindings();

private:
  bool japanese_;
  std::array<int, 96> buttons_{};
  std::array<std::uint8_t, 16> rows_{};
};

} // namespace vitrine::cores::mz80b
