// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"
#include "emu/services.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::nascom {

// The Nascom 1 and 2 keyboard: an 8 x 7 matrix, one row selected at a time through port 0 and its
// seven keys read back active low. The keyboard wiring and key assignments are MAME's
// nascom1.cpp/nascom2 (nascom1_port_00_r and the KEY.0-KEY.7 input ports); the Nascom 2 adds the
// CTRL and [ ] keys. The layout here is the printed keyboard's, row by row, not the matrix order.
class Keyboard {
 public:
  Keyboard(emu::ControllerDefinition& controller, bool nascom2);

  // Reads one input frame into the matrix's eight rows (bits 0-6 active low, bit 7 high).
  void sample(const emu::InputFrame& input);
  [[nodiscard]] std::uint8_t read_row(int row) const { return rows_[static_cast<std::size_t>(row & 7)]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings();

 private:
  struct KeyDef {
    int row;
    int bit;
    const char* control;
    const char* label;
    const char* alt;
    const char* label1;  // Nascom 1's printed legends where they differ
    const char* alt1;
    bool nascom1;
    bool nascom2;
  };
  [[nodiscard]] KeyDef find(const char* control) const;

  bool nascom2_ = true;
  std::array<std::array<int, 7>, 8> button_index_{};
  std::array<std::uint8_t, 8> rows_{};
};

} // namespace vitrine::cores::nascom
