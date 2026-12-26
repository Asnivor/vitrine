// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Texas Instruments' Compact Computer 40. See cc40.cpp and docs/cc40.md.
const emu::CoreFactory& cc40_factory();

} // namespace vitrine::cores
