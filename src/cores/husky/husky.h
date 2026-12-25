// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The DVW Husky (1981) and the Husky Hunters (1983 and 1984): see docs/husky.md.
[[nodiscard]] const emu::CoreFactory& husky_factory();

} // namespace vitrine::cores
