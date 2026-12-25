// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::aquariusplus {

// The Aquarius+ loads from its SD card, so a program by itself is put on one, with the file "autoexec" that plusBASIC
// runs when it starts.

// A card's image: whole blocks, with a partition table or a boot sector at the front.
[[nodiscard]] bool is_card_image(std::span<const std::uint8_t> bytes);

// What RUN takes, by its name's ending: machine code (.aqx), BASIC (.baq, .bas, .caq) and cartridges (.rom, .bin).
[[nodiscard]] bool is_program_name(std::string_view name);

// A card with these files, which starts the first program of them, those in the topmost folder before others.
// nullopt when there is no program.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::aquariusplus
