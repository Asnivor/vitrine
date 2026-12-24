// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Commander X16 of 2023: a 65C02 at 8 MHz with VERA for its picture, voices and SD card, and a YM2151.
[[nodiscard]] const emu::CoreFactory& x16_factory();

} // namespace vitrine::cores
