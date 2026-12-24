// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

struct CardFile {
  std::string name; // folders before it, each with a "/" after it: "GAME/TILES.BIN"
  std::vector<std::uint8_t> data;
};

// A card with these files on it: one FAT32 partition, as a camera or a PC formats them. The same files make the same
// card, whenever and wherever.
[[nodiscard]] std::vector<std::uint8_t> make_fat32_card(std::span<const CardFile> files);

} // namespace vitrine::devices
