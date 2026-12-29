// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Electronic games on Matsushita's MN1400, a model for each (docs/mn1400.md).
[[nodiscard]] const emu::CoreFactory& mn1400_factory();

} // namespace vitrine::cores
