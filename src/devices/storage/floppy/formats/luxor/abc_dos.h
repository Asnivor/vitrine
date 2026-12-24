// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The disks of ABC-DOS and UFD-DOS, the Luxor ABC machines' own, as sector images. README.md has the layout, which was
// worked out from the disks in MAME's software lists.

inline constexpr std::size_t kAbcSectorBytes = 256;
inline constexpr std::size_t kAbcSectorHeader = 3; // the file's number and the sector's place in it, before its data

// How an image has a disk's sectors. The usual one: each track's sectors by their numbers, and all of side 0 before all
// of side 1.
struct AbcSectorOrder {
  bool dos_sectors = false;     // an ABC 830 track's sectors as DOS counts them
  bool alternate_sides = false; // the two sides' tracks by turns
  bool operator==(const AbcSectorOrder&) const = default;
};

// The place, from 0, that DOS gives the sector with the number `sector` (1 to 16) of an ABC 830 track.
[[nodiscard]] int abc_dos_place(int sector);

struct AbcDosFile {
  std::array<char, 11> name{};      // eight letters and three, padded with spaces
  std::size_t recorded_sectors = 0; // as the directory has it, with the list of its parts; 0 where the DOS keeps none
  std::vector<std::size_t> sectors; // its data's, as DOS counts them: those that are marked as this file's
};

// Where the sector that DOS counts as `sector` is in an image of `bytes`; nothing for one that isn't there.
[[nodiscard]] std::optional<std::size_t> abc_dos_offset(std::size_t bytes, AbcSectorOrder order, std::size_t sector);

// The files in the directory whose own sectors agree with it.
[[nodiscard]] std::vector<AbcDosFile> abc_dos_files(std::span<const std::uint8_t> image, AbcSectorOrder order);

// The order in which an image's files make sense; nothing if there are none (a disk of CP/M's, or an empty one).
[[nodiscard]] std::optional<AbcSectorOrder> abc_sector_order(std::span<const std::uint8_t> image);

} // namespace vitrine::devices
