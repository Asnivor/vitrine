// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Fujitsu's FM-11, the business machine beside the FM-7.
[[nodiscard]] const emu::CoreFactory& fm11_factory();

} // namespace vitrine::cores
