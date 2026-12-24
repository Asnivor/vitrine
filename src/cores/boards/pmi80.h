// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tesla's PMI-80 school computer. See pmi80.cpp and docs/pmi80.md.
const emu::CoreFactory& pmi80_factory();

} // namespace vitrine::cores
