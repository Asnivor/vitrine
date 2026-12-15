// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Commodore CBM-II range (see docs/cbm2.md).
[[nodiscard]] const emu::CoreFactory& cbm2_factory();

} // namespace vitrine::cores
