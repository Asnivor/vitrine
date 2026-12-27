// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Unisonic's Champion 2711: see champion2711.cpp.
[[nodiscard]] const emu::CoreFactory& champion2711_factory();

} // namespace vitrine::cores
