// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tiger's K-2-8 of 1981, with an 8021 and a Votrax voice (docs/k28o.md). The one of 1985 is `k28`.
[[nodiscard]] const emu::CoreFactory& k28o_factory();

} // namespace vitrine::cores
