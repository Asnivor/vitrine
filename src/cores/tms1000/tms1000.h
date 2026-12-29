// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Games with lights whose whole works is a TMS1000 or one of its relations: Simon, Merlin, Electronic Quarterback...
const emu::CoreFactory& tms1000_factory();

} // namespace vitrine::cores
