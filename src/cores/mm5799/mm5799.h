// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Electronic games on National's MM5799, a model for each (docs/mm5799.md).
[[nodiscard]] const emu::CoreFactory& mm5799_factory();

} // namespace vitrine::cores
