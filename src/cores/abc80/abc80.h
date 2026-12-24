// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Luxor ABC 80 (docs/abc80.md).
[[nodiscard]] const emu::CoreFactory& abc80_factory();

} // namespace vitrine::cores
