// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// RCA's Studio II and the consoles made from it: see studio2.cpp.
[[nodiscard]] const emu::CoreFactory& studio2_factory();

} // namespace vitrine::cores
