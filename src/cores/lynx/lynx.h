// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Camputers Lynx: 48K, 96K and 128K (see docs/lynx.md).
[[nodiscard]] const emu::CoreFactory& lynx_factory();

} // namespace vitrine::cores
