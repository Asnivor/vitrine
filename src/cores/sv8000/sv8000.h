// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Bandai's Super Vision 8000 (TV Jack 8000): see sv8000.cpp.
[[nodiscard]] const emu::CoreFactory& sv8000_factory();

} // namespace vitrine::cores
