// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tandy's TRS-80 Model I (Level I and Level II, with or without the Expansion Interface) and Model III.
[[nodiscard]] const emu::CoreFactory& trs80_factory();

} // namespace vitrine::cores
