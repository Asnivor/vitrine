// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::devices {

// Is this the start of an HP 150's MS-DOS disk? Its first sector begins with a jump and the name of its maker, as on
// any MS-DOS disk: EB xx 90 "HP150". That is also looked for a little way into the file, for images with their tracks
// (IMD, TD0), which begin with a comment.
[[nodiscard]] inline bool is_hp150_disk(std::span<const std::uint8_t> start) {
  constexpr std::size_t kFar = 0x2000;
  constexpr std::string_view kName = "HP150";
  start = start.first(std::min(start.size(), kFar));
  for (auto at = start.begin(); at != start.end(); ++at) {
    at = std::search(at, start.end(), kName.begin(), kName.end(),
                     [](std::uint8_t byte, char letter) { return byte == static_cast<std::uint8_t>(letter); });
    if (at == start.end()) {
      return false;
    }
    if (at - start.begin() >= 3 && at[-1] == 0x90 && at[-3] == 0xEB) {
      return true;
    }
  }
  return false;
}

} // namespace vitrine::devices
