// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::pk8000 {

// The keyboard: ten lines of eight reed switches. The machine chooses a line by its number and reads its contacts, low
// when closed.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  [[nodiscard]] std::uint8_t line(int number) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::pk8000
