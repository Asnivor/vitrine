// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::dvk {

// The DVK-1 and the DVK-2, which the core makes for those two models.
std::unique_ptr<emu::Core> create_dvk1(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::dvk
