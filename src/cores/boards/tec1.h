// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Talking Electronics' TEC-1 and TEC-1A. See tec1.cpp and docs/tec1.md.
const emu::CoreFactory& tec1_factory();

} // namespace vitrine::cores
