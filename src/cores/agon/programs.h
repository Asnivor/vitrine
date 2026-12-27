// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::agon {

// Everything comes into an Agon on its SD card, so a program by itself is put on one, with the file autoexec.txt whose
// lines MOS carries out when it starts.

// A card's image: whole blocks, with a partition table or a boot sector at the front.
[[nodiscard]] bool is_card_image(std::span<const std::uint8_t> bytes);

// A card with these files, which starts the first program of them, those in the topmost folder before others: machine
// code with MOS's header (.bin), or BASIC (.bas, .bbc), for which the card gets `basic`, BBC BASIC, as well. If the
// files are all in one folder, the card has what is in it. nullopt when there is no program that can start.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> card_with(std::span<const emu::NamedFile> files,
                                                                 std::span<const std::uint8_t> basic);

} // namespace vitrine::agon
