// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::atari030 {

constexpr std::size_t kRomSize = 512 * 1024;

[[nodiscard]] std::span<const emu::FirmwareRequirement> firmware_files();
// The TOS that the settings ask for, or EmuTOS where Atari's isn't here. Throws std::runtime_error with neither.
[[nodiscard]] std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params);

// The files that the Falcon's core has as well: the keyboard's ROM and EmuTOS, whose 512K image is for both machines.
void add_shared_files(std::vector<emu::FirmwareRequirement>& files);
// EmuTOS in the language that the settings ask for, or in English; empty if it isn't here.
[[nodiscard]] std::vector<std::uint8_t> load_emutos(const emu::CoreCreateParams& params);

// The "language" setting, and the number that TOS's settings have for one of its values.
void add_languages(emu::SettingsSchema& schema);
[[nodiscard]] std::uint8_t language_number(std::string_view language);

} // namespace vitrine::cores::atari030
