// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The BBC Micro: the Model B, A and B+, the Master 128 and the Master Compact (see docs/bbcmicro.md).
[[nodiscard]] const emu::CoreFactory& bbcmicro_factory();

} // namespace vitrine::cores
