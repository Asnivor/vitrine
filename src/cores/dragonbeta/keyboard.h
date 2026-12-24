// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <span>
#include <vector>

namespace vitrine::cores::dragonbeta {

// A key: its control's name, the row of the matrix it is on (0 to 9), and its bit there (6 leaves the shifter first).
struct Key {
  const char* control;
  int row, bit;
};

[[nodiscard]] std::span<const Key> keys();
[[nodiscard]] std::vector<emu::KeyboardRow> keyboard_rows();

} // namespace vitrine::cores::dragonbeta
