// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Atari's 7800 ProSystem, which plays the 2600's cartridges as well. See docs/atari7800.md.
[[nodiscard]] const emu::CoreFactory& atari7800_factory();

} // namespace vitrine::cores
