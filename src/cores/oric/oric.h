// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Oric: the Oric-1 (16K and 48K) and the Atmos, with their tapes and the Microdisc and Jasmin disk
// interfaces (see docs/oric.md).
[[nodiscard]] const emu::CoreFactory& oric_factory();

} // namespace vitrine::cores
