// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Sord M5: Sord's small Z80 home computer (1983), a TMS9918/9929, an SN76489, a Z80 CTC and a 4K cassette
// machine that took BASIC-I/G/F and games on cartridges.
[[nodiscard]] const emu::CoreFactory& m5_factory();

} // namespace vitrine::cores
