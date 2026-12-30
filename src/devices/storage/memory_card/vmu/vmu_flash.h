// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

constexpr std::size_t kVmuFlashSize = 0x20000;

// What a file for the Dreamcast's Visual Memory is: its whole flash memory, the same with every four bytes turned
// round (the Nexus card's .dcm), a game by itself (.vms), a game's saved data by itself (.vms
// too), or a game behind its entry in the directory (.dci).
enum class VmuFile : std::uint8_t { None, Flash, TurnedFlash, Game, Entry, Data };

// By the contents; `size` is the file's where `data` is only its beginning.
[[nodiscard]] VmuFile vmu_file(std::span<const std::uint8_t> data, std::uint64_t size);

// A flash memory as the console leaves it when it has cleared one: no files, 200 blocks free.
[[nodiscard]] std::vector<std::uint8_t> blank_vmu_flash();
// One with what is in `file`, called `name` in the directory. Empty if the file is none of ours.
[[nodiscard]] std::vector<std::uint8_t> vmu_flash_with(std::span<const std::uint8_t> file, std::string_view name);

} // namespace vitrine::devices
