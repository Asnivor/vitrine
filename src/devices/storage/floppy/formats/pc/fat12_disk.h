// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

struct Fat12File {
  std::string name; // "NAME.EXT"
  std::span<const std::uint8_t> data;
};

// A name as an MS-DOS directory can have it: capitals, 8 and 3 characters, and none of those that it bars. What a
// game's collection adds after its title in brackets goes first ("Zorro (1986)(US Gold).com" is ZORRO.COM).
[[nodiscard]] std::string fat12_name(std::string_view name);

// A 720K disk (80 tracks of two sides, 9 sectors of 512 bytes) with these files in its only directory, or nothing when
// they don't fit or two have one name.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> make_fat12_720k(std::span<const Fat12File> files);

} // namespace vitrine::devices
