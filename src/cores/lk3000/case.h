// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

#include <cstddef>

namespace vitrine::cores::lk3000 {

inline constexpr int kClockHz = 2'000'000; // half the crystal's
inline constexpr std::size_t kPlaces = 16; // of the display

// The case with its keys and its display, which has the segments of the DL1414s in their order.
[[nodiscard]] const handhelds::Game& machine();

} // namespace vitrine::cores::lk3000
