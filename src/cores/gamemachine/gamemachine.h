// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// VTech's Game Machine and its hand-held 4 in 1: see gamemachine.cpp.
[[nodiscard]] const emu::CoreFactory& gamemachine_factory();

} // namespace vitrine::cores
