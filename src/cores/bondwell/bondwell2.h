// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::bondwell {

// The Bondwell 2: a laptop with an LCD.
[[nodiscard]] std::unique_ptr<emu::Core> make_bondwell_2(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::bondwell
