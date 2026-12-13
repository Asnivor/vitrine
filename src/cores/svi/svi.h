// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Spectravideo SVI-318 and SVI-328: the core's factory.
[[nodiscard]] const emu::CoreFactory& svi_factory();

} // namespace vitrine::cores
