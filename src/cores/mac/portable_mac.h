// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>
#include <string_view>

namespace vitrine::cores::macportable {

// Whether the `model` setting names one of these: the Macintosh Portable and the PowerBook 100.
[[nodiscard]] bool has_model(std::string_view model);
[[nodiscard]] std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::macportable
