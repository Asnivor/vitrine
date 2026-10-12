// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <span>
#include <string_view>

namespace vitrine::cores {

// Every core compiled into this build, in launcher order.
[[nodiscard]] std::span<const emu::CoreFactory* const> all_cores();

// nullptr if no core has that id.
[[nodiscard]] const emu::CoreFactory* find_core(std::string_view id);

} // namespace vitrine::cores
