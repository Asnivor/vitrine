// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::husky {

// The Husky's four rows of ten keys or the Hunters' seven of eight, and the power key, which has a line of its own.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool first_husky);

  void sample(const emu::InputFrame& input) { keys_.sample(input); }

  // The columns, low where a key is down in any of the rows whose bit is low.
  [[nodiscard]] std::uint32_t columns(std::uint8_t rows) const;
  [[nodiscard]] bool power() const { return keys_.pressed(power_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard keys_;
  std::size_t power_;
};

} // namespace vitrine::cores::husky
