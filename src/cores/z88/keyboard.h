// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "cores/z88/legends.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::z88 {

// The 64 keys: eight rows on the processor's upper address lines, eight columns read by Blink. The controls are named
// after the British keys whichever country's legends are on them, so a key keeps its control.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, Country country);

  void sample(const emu::InputFrame& input) { keys_.sample(input); }

  // The columns, low where a key is down, of the rows whose bit is low.
  [[nodiscard]] std::uint8_t columns(std::uint8_t rows) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  static constexpr std::size_t kRows = 8;

  MatrixKeyboard keys_;
};

} // namespace vitrine::cores::z88
