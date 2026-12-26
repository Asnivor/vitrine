// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Cromemco's Single Card Computers, the MCB-216 and the CB-308. See cromemco.cpp and docs/cromemco.md.
const emu::CoreFactory& cromemco_factory();

} // namespace vitrine::cores
