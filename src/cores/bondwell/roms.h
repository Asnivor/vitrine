// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::cores::bondwell {

// One of the ROMs, which are all of 4K. Throws if the file isn't there.
[[nodiscard]] std::vector<std::uint8_t> required_rom(const emu::CoreCreateParams& params, const std::string& id);

} // namespace vitrine::cores::bondwell
