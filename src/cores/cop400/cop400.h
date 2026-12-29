// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Electronic games with lights on National Semiconductor's COP400 processors, a model for each (docs/cop400.md).
[[nodiscard]] const emu::CoreFactory& cop400_factory();

} // namespace vitrine::cores
