// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Nintendo's Game & Watch, Micro Vs. System and their kin: pocket games on Sharp's processors for liquid crystal
// displays.
const emu::CoreFactory& gamewatch_factory();

// The other makers' games on the same processors: Konami, Tiger Electronics, Elektronika, Tronica and VTech.
const emu::CoreFactory& lcdgames_factory();
const emu::CoreFactory& rzone_factory();

} // namespace vitrine::cores
