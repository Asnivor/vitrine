// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Amstrad CPC 464, 664 and 6128, the 464 Plus and 6128 Plus, and the GX4000: a port of CPCHawk.
[[nodiscard]] const emu::CoreFactory& amstradcpc_factory();

} // namespace vitrine::cores
