// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tiger's K-2-8, the talking computer that teaches to spell and to reckon (docs/k28.md).
[[nodiscard]] const emu::CoreFactory& k28_factory();

} // namespace vitrine::cores
