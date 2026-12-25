// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Xerox 820 and 820-II, and the Ferguson Big Board that they come from (xerox820).
[[nodiscard]] const emu::CoreFactory& xerox820_factory();

} // namespace vitrine::cores
