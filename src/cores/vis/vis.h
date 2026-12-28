// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Tandy's Video Information System, sold by Memorex. See docs/vis.md.
[[nodiscard]] const emu::CoreFactory& vis_factory();

} // namespace vitrine::cores
