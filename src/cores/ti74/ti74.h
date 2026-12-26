// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Texas Instruments' TI-74 and TI-95. See ti74.cpp and docs/ti74.md.
const emu::CoreFactory& ti74_factory();

} // namespace vitrine::cores
