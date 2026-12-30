// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

constexpr std::size_t kPsxCardSize = 0x20000;

// What a file for a PlayStation's memory card is: all of a card, alone or behind the header of a program or a device
// that read it; or one saved file.
enum class PsxCardFile : std::uint8_t {
  None,
  Card,         // .mcr, .mcd, .psm, .ddf and others
  DexDrive,     // .gme
  GameStation,  // .mem and .vgs, of Connectix
  Entry,        // .mcs: a file behind its entry in the directory
  ActionReplay, // .psx: a file behind its name and title
  Save          // a file by itself
};

// By the contents; `size` is the file's where `data` is only its beginning.
[[nodiscard]] PsxCardFile psx_card_file(std::span<const std::uint8_t> data, std::uint64_t size);
// Whether a saved file, from its title on, is a program for the PocketStation.
[[nodiscard]] bool is_pocketstation_program(std::span<const std::uint8_t> save);

// A card as the console formats it, without files.
[[nodiscard]] std::vector<std::uint8_t> blank_psx_card();
// One with what is in `file`. A save that doesn't say what it is called gets its name from `name`, the file's.
// Empty if it is none of the kinds above.
[[nodiscard]] std::vector<std::uint8_t> psx_card_with(std::span<const std::uint8_t> file, std::string_view name);

} // namespace vitrine::devices
