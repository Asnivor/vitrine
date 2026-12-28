// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Mattel's Intellivision: see intellivision.cpp.
[[nodiscard]] const emu::CoreFactory& intellivision_factory();

} // namespace vitrine::cores
