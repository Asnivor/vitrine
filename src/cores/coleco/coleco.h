// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Coleco's ColecoVision and the consoles that are the same inside: see coleco.cpp.
[[nodiscard]] const emu::CoreFactory& coleco_factory();

} // namespace vitrine::cores
