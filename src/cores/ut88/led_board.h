// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::ut88 {

// The UT-88's first module on its own: six digits and a keypad.
[[nodiscard]] std::unique_ptr<emu::Core> make_led_board(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ut88
