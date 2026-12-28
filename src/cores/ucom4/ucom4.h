// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Electronic games with lamps and simple displays on NEC's uCOM-4 processors, a model for each (docs/ucom4.md).
[[nodiscard]] const emu::CoreFactory& ucom4_factory();

} // namespace vitrine::cores
