// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Visual 1050, a CP/M Plus machine with a second processor for its display.
[[nodiscard]] const emu::CoreFactory& v1050_factory();

} // namespace vitrine::cores
