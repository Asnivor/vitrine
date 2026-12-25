// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <array>
#include <vector>

namespace vitrine::cores::zx81 {

// The Ringo R-470's keys that stand for SHIFT and another, and the one that turns its picture over.
struct RingoKey {
  const char* control;
  int row; // of the forty keys, and the column
  int column;
};
inline constexpr std::array<RingoKey, 7> kRingoKeys{{{"Key Left", 0, 4},
                                                     {"Key Down", 0, 5},
                                                     {"Key Up", 0, 6},
                                                     {"Key Right", 0, 7},
                                                     {"Key Graphics", 0, 8},
                                                     {"Key Delete", 0, 9},
                                                     {"Key Function", 2, 9}}};
inline constexpr const char* kRingoInverseKey = "Key Inverse Video";

// The keyboards as they look, with their printing: the ZX81's, which its Timex and Microdigital copies share, and the
// Ringo's.
std::vector<emu::KeyboardRow> sinclair_keyboard_rows();
std::vector<emu::KeyboardRow> ringo_keyboard_rows();

} // namespace vitrine::cores::zx81
