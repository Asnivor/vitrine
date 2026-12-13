// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Texas Instruments TI-99/4A, including the European 50 Hz console.
[[nodiscard]] const emu::CoreFactory& ti99_factory();

} // namespace vitrine::cores
