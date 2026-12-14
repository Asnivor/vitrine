// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Exelvision's EXL 100 (1984) and Exeltel (1986): French home computers built around TI's TMS7000
// microcontrollers, with an infrared keyboard, TI's TMS3556 display processor and TMS5220 speech.
[[nodiscard]] const emu::CoreFactory& exl100_factory();

} // namespace vitrine::cores
