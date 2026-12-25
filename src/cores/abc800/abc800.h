// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Luxor ABC 800, 802 and 806 (docs/abc800.md).
[[nodiscard]] const emu::CoreFactory& abc800_factory();

} // namespace vitrine::cores
