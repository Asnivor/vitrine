// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Telmac 1800 and 2000 and the Oscom Nano. See telmac.cpp and docs/telmac.md.
const emu::CoreFactory& telmac_factory();

} // namespace vitrine::cores
