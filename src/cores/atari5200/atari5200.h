// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Atari's 5200 SuperSystem of 1982 (docs/atari5200.md).
[[nodiscard]] const emu::CoreFactory& atari5200_factory();

} // namespace vitrine::cores
