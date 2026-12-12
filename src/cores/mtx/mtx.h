// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Memotech MTX range: the MTX500 (32K), the MTX512 (64K) and the RS128 (128K).
[[nodiscard]] const emu::CoreFactory& mtx_factory();

} // namespace vitrine::cores
