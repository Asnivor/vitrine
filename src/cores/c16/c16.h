// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Commodore 16, C116 and Plus/4 (docs/c16.md).
[[nodiscard]] const emu::CoreFactory& c16_factory();

} // namespace vitrine::cores
