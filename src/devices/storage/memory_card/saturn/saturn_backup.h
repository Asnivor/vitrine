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

// The Saturn's backup memories: what a file of one is, the saves in it, and single saves (.bup).
namespace vitrine::devices {

constexpr std::size_t kSaturnMemory = 0x8000;     // the console's own
constexpr std::size_t kSaturnCartridge = 0x80000; // Sega's Backup Memory cartridge
constexpr std::size_t kSaturnBupHeader = 64;
constexpr std::size_t kSaturnNameLength = 11, kSaturnCommentLength = 10;

// A formatted memory within a file. The bus has only every second byte of one, and many programs keep the others too.
struct SaturnBackup {
  std::size_t offset = 0; // in the file
  std::size_t size = 0;   // of the memory
  std::size_t block = 0;
  bool spaced = false; // with a byte that means nothing before each
};
// Whether a file that begins with these bytes is one, by the first 2K at least.
[[nodiscard]] bool is_saturn_backup(std::span<const std::uint8_t> start);
// More than one where the console's own is followed by the cartridge's; none if the file is something else.
[[nodiscard]] std::vector<SaturnBackup> saturn_backups(std::span<const std::uint8_t> file);
[[nodiscard]] std::vector<std::uint8_t> saturn_backup_in(std::span<const std::uint8_t> file, const SaturnBackup& part);
void put_saturn_backup(std::span<std::uint8_t> file, const SaturnBackup& part, std::span<const std::uint8_t> memory);
[[nodiscard]] std::vector<std::uint8_t> spaced_saturn_backup(std::span<const std::uint8_t> memory);

[[nodiscard]] std::vector<std::uint8_t> blank_saturn_backup(std::size_t size);

struct SaturnSave {
  std::string name;    // as it is kept: ASCII
  std::string comment; // Shift-JIS, half as wide as usual
  std::uint8_t language = 0;
  std::uint32_t date = 0; // in minutes since 1980
  std::vector<std::uint8_t> data;
  std::vector<std::uint16_t> blocks; // where it is in a memory, in order
  std::string problem;               // what is wrong with it, or empty
};
[[nodiscard]] std::vector<SaturnSave> saturn_saves(std::span<const std::uint8_t> memory);
[[nodiscard]] std::size_t saturn_free_bytes(std::span<const std::uint8_t> memory); // for one more save
// False if there is no room.
bool add_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save);
void delete_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save);
void rename_saturn_save(std::span<std::uint8_t> memory, const SaturnSave& save, std::string_view name);

// A save by itself, as most programs exchange them (.bup).
[[nodiscard]] std::optional<SaturnSave> saturn_bup(std::span<const std::uint8_t> file);
[[nodiscard]] std::vector<std::uint8_t> saturn_bup_of(const SaturnSave& save);
[[nodiscard]] std::string saturn_date(std::uint32_t minutes); // "1996-11-30 18:05:00"

// The memory of `size` that a file gives: itself, or a formatted one with the file's saves. Throws std::runtime_error,
// with a reason for the user, if it holds none or they don't fit.
[[nodiscard]] std::vector<std::uint8_t> saturn_backup_with(std::span<const std::uint8_t> file, std::size_t size);

} // namespace vitrine::devices
