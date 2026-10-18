// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The jukebox: one player for every sound chip Vitrine has (docs/jukebox.md §7a). It plays `.ay`
// (ZXAYEMUL) files, tracker modules (PT3, PT2, STC) and VGM/VGZ register logs for the AY and the SAM's
// SAA 1099, with an optional reverb on what is heard. For `.ay`: a flat 64K Z80 machine with an AY-3-8912 and a beeper, run after the format's
// player procedure: the file's blocks in memory, a start-up stub at &0000 that calls the song's
// INIT and then its INTERRUPT 50 times a second. The bus is the Spectrum's (&FFFD/&BFFD, the beeper
// on &FE) or the CPC's (&F4/&F6), found from the first port the song writes, as aylet does.
//
// A file goes in the media slot; its songs are the slot's positions (MediaBay::seek), and the
// controller's Next/Previous Track buttons move between them. The video is a level meter.
[[nodiscard]] const emu::CoreFactory& jukebox_factory();

} // namespace vitrine::cores
