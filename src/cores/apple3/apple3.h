// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Apple's business machine of 1980 and its last model, the III Plus (docs/apple3.md).
[[nodiscard]] const emu::CoreFactory& apple3_factory();

} // namespace vitrine::cores
