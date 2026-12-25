// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>
#include <string_view>

namespace vitrine::cores::maclc {

// Whether the `model` setting names one of these: the Macintosh LC and LC II.
[[nodiscard]] bool has_model(std::string_view model);
[[nodiscard]] std::unique_ptr<emu::Core> create(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::maclc
