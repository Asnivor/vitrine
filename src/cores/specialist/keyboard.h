// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores::specialist {

enum class KeyboardKind {
  Original, // the magazine's: function keys F1 to F11 and CLR over the letters
  Mx,       // the Specialist MX's: ESC first in the top row, TAB in place of REPEAT
};

// The Specialist's keyboard: 12 columns by 6 rows of contacts, wired to the first PPI's pins at both ends, so that a
// program may drive the columns and read the rows, or the other way round. SHIFT is a contact of its own.
class Keyboard {
public:
  static constexpr int kColumns = 12;
  static constexpr int kRows = 6;

  Keyboard(emu::ControllerDefinition& controller, KeyboardKind kind);

  void sample(const emu::InputFrame& input) { matrix_.sample(input); }
  [[nodiscard]] bool shift() const { return matrix_.pressed(shift_); }

  // The rows as read (low for a key down) with these columns driven low, and the columns with these rows.
  [[nodiscard]] std::uint8_t rows(std::uint16_t columns_driven) const;
  [[nodiscard]] std::uint16_t columns(std::uint8_t rows_driven) const;

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }
  [[nodiscard]] static std::map<std::string, std::string> bindings();

private:
  MatrixKeyboard matrix_;
  std::size_t shift_;
};

} // namespace vitrine::cores::specialist
