// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The VTech Laser 110/200/210/310 and the Dick Smith VZ-200/VZ-300 (docs/vtech.md).
[[nodiscard]] const emu::CoreFactory& vtech_factory();

} // namespace vitrine::cores
