// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Rockwell AIM-65. See aim65.cpp and docs/aim65.md.
const emu::CoreFactory& aim65_factory();

} // namespace vitrine::cores
