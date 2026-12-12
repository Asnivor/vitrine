// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Sinclair ZX80: the 4K Integer BASIC machine, and the same hardware with the ZX81's 8K ROM fitted.
[[nodiscard]] const emu::CoreFactory& zx80_factory();

} // namespace vitrine::cores
