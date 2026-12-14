// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Casio PV-2000 ("Rakuga Kids"): a Z80 at 3.58 MHz with a TMS9928A, an SN76489A, 4K of RAM, a
// cartridge slot at &C000 and a cassette interface. One model, NTSC (60 Hz).
[[nodiscard]] const emu::CoreFactory& pv2000_factory();

} // namespace vitrine::cores
