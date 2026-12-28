// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// LJN's Video Art, a console to draw and colour with. See docs/videoart.md.
[[nodiscard]] const emu::CoreFactory& videoart_factory();

} // namespace vitrine::cores
