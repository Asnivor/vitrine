// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>

namespace vitrine::cores::ut88 {

// The machines with a television picture and a full keyboard: every model but the UT-88's first module.
[[nodiscard]] std::unique_ptr<emu::Core> make_text_machine(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::ut88
