// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Electronic games on General Instrument's PIC1650 and PIC1655, a model for each (docs/pic165x.md).
[[nodiscard]] const emu::CoreFactory& pic165x_factory();

} // namespace vitrine::cores
