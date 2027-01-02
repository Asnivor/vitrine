// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::aquariusplus {

// A USB keyboard with American keys, as the one built into the Aquarius+ Mini. Its keys go to programs twice: in the
// Aquarius's matrix, and as characters in a buffer.
[[nodiscard]] std::vector<MatrixRow> keyboard_rows();

// The characters a key gives alone and with Shift, or 0.
struct KeyCharacters {
  const char* control;
  std::uint8_t plain;
  std::uint8_t shifted;
};
[[nodiscard]] std::span<const KeyCharacters> key_characters();

// What two characters make, the first typed with the right Alt held: an accent and a letter, as " and a. The second
// where they make nothing.
[[nodiscard]] std::uint8_t compose(std::uint8_t first, std::uint8_t second);

} // namespace vitrine::cores::aquariusplus
