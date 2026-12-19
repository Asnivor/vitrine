// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Robotron KC 85 range: the HC 900 / KC 85/2, the KC 85/3 and the KC 85/4 and 85/5.
[[nodiscard]] const emu::CoreFactory& kc85_factory();

} // namespace vitrine::cores
