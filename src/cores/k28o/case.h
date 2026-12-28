// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

namespace vitrine::cores::k28o {

constexpr int kClockHz = 3'579'545; // the 8021's
constexpr int kCycleClocks = 30;

// The first K-2-8's case, its display and its keys. A line is one of the seven columns, and each has eight keys.
[[nodiscard]] const handhelds::Game& machine();

} // namespace vitrine::cores::k28o
