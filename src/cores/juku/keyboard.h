// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"
#include "emu/core.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::juku {

// Sixteen columns, chosen by a decoder, of six keys, whose number a priority encoder (a 74148) gives.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  // What port B of the first PPI reads with a column chosen: the encoder's code and whether any key is down in the
  // lowest four bits, two straps, and Shift and Ctrl, everything low when active.
  [[nodiscard]] std::uint8_t read(int column) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::juku
