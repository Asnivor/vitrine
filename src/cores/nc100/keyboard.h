// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/nc100/legends.h"
#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::nc100 {

// The NCs' 64 keys, read as ten bytes. The NC200 has the digits on other contacts than the NC100 and NC150.
class Keyboard {
public:
  static constexpr int kLines = 10;

  Keyboard(emu::ControllerDefinition& controller, Country country, bool nc200);

  void sample(const emu::InputFrame& input) { keys_.sample(input); }
  // A set bit for each key down.
  [[nodiscard]] std::uint8_t line(std::size_t index) const { return static_cast<std::uint8_t>(keys_.line(index)); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard keys_;
};

} // namespace vitrine::cores::nc100
