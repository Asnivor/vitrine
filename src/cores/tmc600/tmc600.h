// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Telercas's Telmac TMC-600 of Finland, with a CDP1802 and RCA's video system. See tmc600.cpp and docs/tmc600.md.
const emu::CoreFactory& tmc600_factory();

} // namespace vitrine::cores
