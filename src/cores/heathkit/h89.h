// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::heathkit {

// The all-in-one machines: the H88 and the H89.
[[nodiscard]] std::unique_ptr<emu::Core> create_h89(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::heathkit
