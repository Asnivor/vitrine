// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::falcon030 {

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// The TOS that the settings ask for, or EmuTOS where Atari's isn't here. Throws std::runtime_error with neither.
[[nodiscard]] std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::falcon030
