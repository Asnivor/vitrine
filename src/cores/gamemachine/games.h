// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

#include <span>

namespace vitrine::cores::gamemachine {

inline constexpr int kDigits = 12;
inline constexpr int kLamps = 4;       // which the hand-held one has over its digits
inline constexpr int kLampSegment = 8; // which is always on
inline constexpr int kFirstKeys = 1;   // what a line answers for its key of one row
inline constexpr int kSecondKeys = 2;  // and of the other

struct Machine {
  handhelds::Game game;
  const char* label = ""; // on the chip
  const char* sha1 = "";  // of its program
  bool table_top = false; // with a sound circuit, and no lamps
};

[[nodiscard]] std::span<const Machine* const> machines();

} // namespace vitrine::cores::gamemachine
