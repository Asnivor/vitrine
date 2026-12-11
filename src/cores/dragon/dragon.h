// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Dragon 32 and 64 (docs/dragon.md).
[[nodiscard]] const emu::CoreFactory& dragon_factory();

} // namespace vitrine::cores
