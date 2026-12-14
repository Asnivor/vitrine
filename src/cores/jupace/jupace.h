// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Jupiter Cantab's Jupiter Ace (1982): a Z80 at 3.25 MHz running FORTH, with a 1K video RAM and a 1K character
// RAM the ULA reads to draw 32 x 24 characters, and RAM packs of up to 48K.
[[nodiscard]] const emu::CoreFactory& jupace_factory();

} // namespace vitrine::cores
