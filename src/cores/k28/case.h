// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/handhelds/handheld.h"

namespace vitrine::cores::k28 {

constexpr int kMainClockHz = 320'000; // the TMS1400's, half of the speech processor's

// The K-2-8's case, its display and its keys: the lines are the TMS1400's outputs O0 to O7, then R5.
[[nodiscard]] const handhelds::Game& machine();

} // namespace vitrine::cores::k28
