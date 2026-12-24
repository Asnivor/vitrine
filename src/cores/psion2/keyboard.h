// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::psion2 {

// The 36 keys: seven rows of five that the gate array's counter selects, and ON/CLEAR, which has a line of its own.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool first_organiser);

  void sample(const emu::InputFrame& input) { keys_.sample(input); }

  // Port 5's bits 2 to 6, low where a key is down in any of the rows whose bit is low.
  [[nodiscard]] std::uint8_t columns(std::uint8_t rows) const;
  [[nodiscard]] bool on() const { return keys_.pressed(on_); }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return keys_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard keys_;
  std::size_t on_;
};

} // namespace vitrine::cores::psion2
