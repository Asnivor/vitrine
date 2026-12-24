// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Acorn's Eurocard computers, the Systems 1 to 5 (docs/acornsys.md).
[[nodiscard]] const emu::CoreFactory& acornsys_factory();

} // namespace vitrine::cores
