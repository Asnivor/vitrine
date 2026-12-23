// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::pasopia {

// The keyboards: twelve columns of eight contacts, chosen as one of four in one of three groups. The two machines
// differ in the keypad and the editing keys, some of which the Pasopia 7 puts in pairs on one key.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, bool seven);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }

  // The PIO's port B with `select` on its port A: a column of each group on bits 0 to 3, the groups on bits 4 to 6.
  // A closed contact reads low.
  [[nodiscard]] std::uint8_t rows(std::uint8_t select) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  // For both machines: a control has the same host key on each that has it.
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::pasopia
