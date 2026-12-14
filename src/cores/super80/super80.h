// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Dick Smith Super-80 range: V1.2, V2.2, El Graphix 4, the colour board (8R0/V3.7) and the 6845-based
// Super-80R and Super-80V.
[[nodiscard]] const emu::CoreFactory& super80_factory();

} // namespace vitrine::cores
