// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The MGT SAM Coupé: a 6 MHz Z80B, the VGT-200 ASIC (paging, four video modes, a 128-colour
// palette, line interrupts, memory contention), the SAA 1099 and a beeper. See docs/samcoupe.md.
[[nodiscard]] const emu::CoreFactory& samcoupe_factory();

} // namespace vitrine::cores
