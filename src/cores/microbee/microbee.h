// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Applied Technology / Microbee Systems Microbee range: the 16K Standard, 32K IC, PC85, 56K/64K
// disk model and 128K.
[[nodiscard]] const emu::CoreFactory& microbee_factory();

} // namespace vitrine::cores
