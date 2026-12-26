// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Heathkit's ET-3400 and ET-3400A trainers. See et3400.cpp and docs/et3400.md.
const emu::CoreFactory& et3400_factory();

} // namespace vitrine::cores
