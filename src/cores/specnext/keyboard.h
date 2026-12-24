// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::specnext {

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows();

// The Next's keyboard of 58 keys: the Spectrum's 40, second shifts, and 16 that each stand for two of those together,
// as the Spectrum+'s do. The Next also shows the 16 by themselves in registers &B0 and &B1.
class Keyboard {
public:
  explicit Keyboard(emu::ControllerDefinition& controller);

  // `separate` (register &68 bit 4): the 16 are not to press their two keys.
  void sample(const emu::InputFrame& input, bool separate);
  // A joystick set to be keys: contact `bit` of a half row.
  void press(std::size_t row, int bit) { rows_[row] = static_cast<std::uint8_t>(rows_[row] | (1 << bit)); }

  // The five contacts of the half rows that port &xxFE's high byte selects, a 0 for each key down.
  [[nodiscard]] std::uint8_t read(std::uint8_t select) const;
  [[nodiscard]] std::uint8_t extended(int reg) const { return extended_[static_cast<std::size_t>(reg)]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const { return matrix_.layout(); }

private:
  static constexpr std::size_t kExtendedKeys = 16;

  MatrixKeyboard matrix_;
  std::array<std::size_t, kExtendedKeys> extended_keys_{};
  std::array<std::uint8_t, 8> rows_{};
  std::array<std::uint8_t, 2> extended_{};
};

} // namespace vitrine::cores::specnext
