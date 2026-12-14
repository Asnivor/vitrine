// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Mattel Aquarius: Mattel's 1983 home computer, designed by Radofin, with a 3.58 MHz Z80, 2K of RAM,
// a 40 x 25 character display through a TEA1002 colour encoder, and its Mini Expander (an AY-3-8910, two
// hand controllers and RAM cartridge slots). NTSC, PAL and the Aquarius II.
[[nodiscard]] const emu::CoreFactory& aquarius_factory();

} // namespace vitrine::cores
