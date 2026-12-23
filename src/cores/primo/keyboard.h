// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::primo {

enum class KeyboardKind {
  TouchPlate, // the A series: printed keys, felt by touch
  Keys,       // the B series
  ColourKeys, // the C-64: the B series' rows with the A series' signs
};

// Every key has an address of its own, 0 to 63 on A0 to A5, and answers alone.
class Keyboard {
public:
  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  [[nodiscard]] bool down(int address) const;

  [[nodiscard]] KeyboardKind kind() const { return kind_; }
  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  KeyboardKind kind_;
  MatrixKeyboard matrix_;
};

} // namespace vitrine::cores::primo
