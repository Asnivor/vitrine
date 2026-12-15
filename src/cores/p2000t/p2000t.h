// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Philips P2000T (teletext display, BASIC cartridge) and P2000M (80-column monitor display).
[[nodiscard]] const emu::CoreFactory& p2000t_factory();

} // namespace vitrine::cores
