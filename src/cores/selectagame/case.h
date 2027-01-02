// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

#include <cstddef>

namespace vitrine::cores::selectagame {

constexpr int kClockHz = 1'125'000; // counts both processors' instructions whole
constexpr std::size_t kGrids = 14;

// The console's case, its display and its buttons. The grids are 0 to 7 for the rows of the field and 8 to 13 for the
// digits; the segments are the display's plates 0 to 13; the buttons' lines are the grids 1 to 6, which ask for them.
[[nodiscard]] const handhelds::Game& machine();
// The same, seen by the player at the home side.
[[nodiscard]] const handhelds::Game& machine_from_home();

} // namespace vitrine::cores::selectagame
