// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::heathkit {

// The H8, the computer with the front panel.
[[nodiscard]] std::unique_ptr<emu::Core> create_h8(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::heathkit
