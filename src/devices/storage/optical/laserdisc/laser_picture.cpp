// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, Copyright (c) 2004-2025 ares team, Near et al

#include "devices/storage/optical/laserdisc/laser_picture.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices::optical {

void put_laser_behind(const LaserPicture& picture, const LaserRow& where, std::span<std::uint32_t> row) {
  constexpr std::uint32_t kBackdropMark = 0xFE;
  constexpr std::uint32_t kOpaque = 0xFF000000U;
  constexpr int kOne = 0x10000;
  constexpr int kFull = 63;
  constexpr std::size_t kChannels = 3;
  const auto width = static_cast<std::size_t>(std::max(picture.width, 0));
  const std::size_t start = static_cast<std::size_t>(std::max(where.line, 0)) * width * kChannels;
  const bool there = width != 0 && start + width * kChannels <= picture.dots.size();
  const std::uint8_t* const line = there ? picture.dots.data() + start : nullptr;
  std::int32_t left = where.first;
  for (std::uint32_t& dot : row) {
    const int over = dot >> 24 == kBackdropMark ? picture.over_backdrop : picture.over_drawn;
    std::array<int, kChannels> disc{};
    const std::int32_t right = left + where.dot;
    if (line != nullptr && over != kFull && left >= 0) {
      const auto from = static_cast<std::size_t>(left >> 16);
      const auto to = static_cast<std::size_t>((right - 1) >> 16);
      if (to < width) {
        // It covers one of the disc's dots or parts of two.
        const int second = to == from ? 0 : static_cast<int>(right & (kOne - 1));
        const int share = second * 256 / where.dot;
        for (std::size_t channel = 0; channel < kChannels; ++channel) {
          disc[channel] =
              (line[from * kChannels + channel] * (256 - share) + line[to * kChannels + channel] * share) / 256;
        }
      }
    }
    const auto mixed = [over, dot](int level, int shift) {
      const int own = static_cast<int>(dot >> shift & 0xFFU);
      return static_cast<std::uint32_t>((own * over + level * (kFull - over) + kFull / 2) / kFull) << shift;
    };
    dot = kOpaque | mixed(disc[0], 16) | mixed(disc[1], 8) | mixed(disc[2], 0);
    left = right;
  }
}

} // namespace vitrine::devices::optical
