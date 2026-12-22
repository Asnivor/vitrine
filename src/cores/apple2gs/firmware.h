// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2gs/machine.h"
#include "emu/core.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::apple2gs {

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_requirements();

// The ROMs of a model. Throws std::runtime_error, naming the file, if one is missing.
[[nodiscard]] Roms load_roms(const emu::CoreCreateParams& params, Model model);

// The system ROM's 256 KB from the files of a model, in the order firmware_requirements() has them.
[[nodiscard]] std::vector<std::uint8_t> system_rom(Model model, std::span<const std::vector<std::uint8_t>> files);

// The Mega II's character sets, 256 characters each with the alternate set's MouseText, a lit dot a one, from its
// 16 KB ROM (eight languages) or the older 4 KB file of the US primary and alternate sets.
[[nodiscard]] std::vector<std::uint8_t> character_sets(std::vector<std::uint8_t> file);

} // namespace vitrine::cores::apple2gs
