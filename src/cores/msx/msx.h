// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The MSX: the home computer standard of ASCII and Microsoft (1983), as made by Philips, Sony, Panasonic, Yamaha,
// Toshiba and others. MSX1 machines of each region (Europe, USA, Japan), or C-BIOS's free BIOS.
[[nodiscard]] const emu::CoreFactory& msx_factory();

} // namespace vitrine::cores
