// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Selchow & Righter's Scrabble Lexor, on Fujitsu's MB8841 (docs/mb8841.md).
[[nodiscard]] const emu::CoreFactory& mb8841_factory();

} // namespace vitrine::cores
