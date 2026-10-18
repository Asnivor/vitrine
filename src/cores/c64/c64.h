// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Commodore 64 (see docs/c64.md).
[[nodiscard]] const emu::CoreFactory& c64_factory();

} // namespace vitrine::cores
