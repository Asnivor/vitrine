// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Sega's Pico, the console with a pen and books for cartridges. See docs/pico.md.
[[nodiscard]] const emu::CoreFactory& pico_factory();

} // namespace vitrine::cores
