// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Radio-86RK (1986) and its family: the 8080-based Soviet home computers Radio-86RK (32K and
// 16K), Mikrosha and Apogey BK-01.
[[nodiscard]] const emu::CoreFactory& radio86rk_factory();

} // namespace vitrine::cores
