// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core_factory.h"

namespace vitrine::cores {

// The Powertran Cortex.
[[nodiscard]] const emu::CoreFactory& cortex_factory();

} // namespace vitrine::cores
