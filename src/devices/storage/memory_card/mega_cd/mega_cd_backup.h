// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The Mega-CD's backup RAM, its own and the cartridge's: the saves in an image of it.
namespace vitrine::devices {

constexpr std::size_t kMegaCdMemory = 0x2000;     // the console's own
constexpr std::size_t kMegaCdCartridge = 0x20000; // Sega's cartridge
constexpr std::size_t kMegaCdNameLength = 11;

struct MegaCdSave {
  std::string name;     // capitals, digits and '_'
  bool guarded = false; // kept with codes that put errors right, 32 bytes in a block of 64
  std::vector<std::uint8_t> data;
  std::string problem; // what is wrong with it, or empty
};

// Whether the last 64 bytes of a file are those of one that the BIOS has formatted.
[[nodiscard]] bool is_mega_cd_backup(std::span<const std::uint8_t> end);
[[nodiscard]] std::vector<std::uint8_t> blank_mega_cd_backup(std::size_t size);
[[nodiscard]] std::vector<MegaCdSave> mega_cd_saves(std::span<const std::uint8_t> memory);
[[nodiscard]] std::size_t mega_cd_free_bytes(std::span<const std::uint8_t> memory); // for one more save, not guarded
// `memory` with these saves instead of its own, or nullopt if there is no room.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> mega_cd_backup_with(std::span<const std::uint8_t> memory,
                                                                           std::span<const MegaCdSave> saves);
// The memory of `size` that a file gives: itself, or a formatted one with the file's saves. Throws std::runtime_error,
// with a reason for the user, if it is something else or they don't fit.
[[nodiscard]] std::vector<std::uint8_t> mega_cd_backup_of(std::span<const std::uint8_t> file, std::size_t size);
[[nodiscard]] std::string mega_cd_name(std::string_view name); // as the memory can have it

} // namespace vitrine::devices
