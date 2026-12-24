// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::x16 {

// The X16 has no other way in than its SD card, so a program by itself is put on one, with the file AUTOBOOT.X16 that
// BASIC looks for when it starts.

// A card's image: whole blocks, with a partition table or a boot sector at the front.
[[nodiscard]] bool is_card_image(std::span<const std::uint8_t> bytes);

// A program (.prg, .cx16, or AUTOBOOT.X16 itself) or BASIC as text (.bas, .basl), by its name's ending.
[[nodiscard]] bool is_program_name(std::string_view name);

// A card with these files, which starts the first program of them, those in the topmost folder before others. If they
// are all in one folder, the card has what is in it. nullopt when there is no program.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files);

} // namespace vitrine::cores::x16
