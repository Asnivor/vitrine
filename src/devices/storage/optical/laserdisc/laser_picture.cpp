// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, Copyright (c) 2004-2025 ares team, Near et al

#include "devices/storage/optical/laserdisc/laser_picture.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace vitrine::devices::optical {

void put_laser_behind(const LaserPicture& picture, const LaserRow& where, std::span<std::uint32_t> row) {
  constexpr std::uint32_t kOpaque = 0xFF000000U;
  constexpr int kOne = 0x10000;
  constexpr int kFull = 63;
  constexpr std::size_t kChannels = 3;
  const auto width = static_cast<std::size_t>(std::max(picture.width, 0));
  const std::size_t start = static_cast<std::size_t>(std::max(where.line, 0)) * width * kChannels;
  const bool there = width != 0 && start + width * kChannels <= picture.dots.size();
  const std::uint8_t* const line = there ? picture.dots.data() + start : nullptr;
  // A division by where.dot, which is the same for the whole row, as a multiplication: exact, as what is divided has
  // no more than 25 bits.
  constexpr int kShift = 44;
  const std::uint64_t one_part =
      where.dot > 0 ? ((std::uint64_t{1} << kShift) / static_cast<std::uint64_t>(where.dot)) + 1 : 0;
  std::int32_t left = where.first;
  for (std::uint32_t& dot : row) {
    const std::int32_t right = left + where.dot;
    const std::uint32_t kind = 0xFFU - (dot >> 24);
    const int over = picture.covers[kind < picture.covers.size() ? kind : 0];
    if (over == kFull) {
      dot |= kOpaque;
      left = right;
      continue;
    }
    std::array<int, kChannels> disc{};
    if (line != nullptr && left >= 0) {
      const auto from = static_cast<std::size_t>(left >> 16);
      const auto to = static_cast<std::size_t>((right - 1) >> 16);
      if (to < width) {
        // It covers one of the disc's dots or parts of two.
        const std::uint8_t* const first = line + from * kChannels;
        if (to == from) {
          disc = {first[0], first[1], first[2]};
        } else {
          const auto second = static_cast<std::uint64_t>(right & (kOne - 1)) * 256U;
          const int share = static_cast<int>((second * one_part) >> kShift);
          const std::uint8_t* const last = line + to * kChannels;
          for (std::size_t channel = 0; channel < kChannels; ++channel) {
            disc[channel] = (first[channel] * (256 - share) + last[channel] * share) >> 8;
          }
        }
      }
    }
    left = right;
    if (over == 0) {
      dot = kOpaque | static_cast<std::uint32_t>(disc[0] << 16 | disc[1] << 8 | disc[2]);
      continue;
    }
    const auto mixed = [over, dot](int level, int shift) {
      const int own = static_cast<int>(dot >> shift & 0xFFU);
      return static_cast<std::uint32_t>((own * over + level * (kFull - over) + kFull / 2) / kFull) << shift;
    };
    dot = kOpaque | mixed(disc[0], 16) | mixed(disc[1], 8) | mixed(disc[2], 0);
  }
}

} // namespace vitrine::devices::optical
