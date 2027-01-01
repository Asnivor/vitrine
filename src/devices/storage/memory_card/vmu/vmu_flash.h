// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

constexpr std::size_t kVmuFlashSize = 0x20000;

struct VmuVmi {
  std::string description_;
  std::string copyright_;
  std::string date_;
  std::string resource_name_;
  std::string memory_name_;
  std::uint16_t mode_ = 0;
  std::uint32_t size_ = 0;
};

// A 108-byte Visual Memory import header.
[[nodiscard]] VmuVmi vmu_vmi(std::span<const std::uint8_t> data);

// What a file for the Dreamcast's Visual Memory is: its whole flash memory, the same with every four bytes turned
// round (the Nexus card's .dcm), a game by itself (.vms), a game's saved data by itself (.vms
// too), or either behind its entry in the directory (.dci).
enum class VmuFile : std::uint8_t { None, Flash, TurnedFlash, Game, Entry, Data };

// By the contents; `size` is the file's where `data` is only its beginning.
[[nodiscard]] VmuFile vmu_file(std::span<const std::uint8_t> data, std::uint64_t size);

// A flash memory as the console leaves it when it has cleared one: no files, 200 blocks free.
[[nodiscard]] std::vector<std::uint8_t> blank_vmu_flash();
// One with what is in `file`, called `name` in the directory. Empty if the file is none of ours.
[[nodiscard]] std::vector<std::uint8_t> vmu_flash_with(std::span<const std::uint8_t> file, std::string_view name);

// `flash` as the kind of file that `kind` is: turned round for a .dcm, else as it is.
[[nodiscard]] std::vector<std::uint8_t> vmu_flash_as(VmuFile kind, std::span<const std::uint8_t> flash);

constexpr std::size_t kVmuBlock = 512, kVmuNameLength = 12;

// A file on it.
struct VmuSave {
  std::array<std::uint8_t, 32> entry{}; // in the directory: its type, name, date and size
  std::vector<std::uint8_t> data;       // whole blocks
  std::size_t index = 0;                // of the entry
  std::vector<std::uint16_t> blocks;
  std::string problem; // what is wrong with it, or empty

  [[nodiscard]] bool game() const;
  [[nodiscard]] std::string name() const;
  [[nodiscard]] std::string date() const; // "1999-09-09 12:00:00"
};
[[nodiscard]] std::vector<VmuSave> vmu_saves(std::span<const std::uint8_t> flash);
[[nodiscard]] std::size_t vmu_free_blocks(std::span<const std::uint8_t> flash);
// A .vms or .dci; a .vms has no name of its own, so it gets the file's.
[[nodiscard]] std::optional<VmuSave> vmu_loose_save(std::span<const std::uint8_t> file, std::string_view name);
[[nodiscard]] std::vector<std::uint8_t> vmu_dci_of(const VmuSave& save);
// False if there is no room. There is for one game, at the start.
bool add_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save);
void delete_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save);
void rename_vmu_save(std::span<std::uint8_t> flash, const VmuSave& save, std::string_view name);
// The file's own description, as far as it is in ASCII.
[[nodiscard]] std::string vmu_save_title(const VmuSave& save);

} // namespace vitrine::devices
