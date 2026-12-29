// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Nintendo's Game Boy Advance, the SP and the Game Boy Micro, over NanoBoyAdvance's emulation (nanoboyadvance/).
const emu::CoreFactory& gba_factory();

} // namespace vitrine::cores
