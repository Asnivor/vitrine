// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Lexicon's LK-3000, the pocket translator whose modules bring the processor along (docs/lk3000.md).
[[nodiscard]] const emu::CoreFactory& lk3000_factory();

} // namespace vitrine::cores
