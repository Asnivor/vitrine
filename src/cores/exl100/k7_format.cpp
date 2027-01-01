// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/k7_format.h"

#include "devices/storage/tape/formats/tape_formats.h"

namespace vitrine::cores::exl100 {
namespace {
constexpr int kZeroHalfPeriod = 1429; // 1225 Hz for half a cycle, in 3.5 MHz tape T-states
constexpr int kOneHalfPeriod = 714;   // 2450 Hz
}

bool is_exelvision_k7(std::span<const std::uint8_t> image) {
  // Not a WAV, CSW or TZX (those carry signatures), and every Exelvision K7 opens with its 0x55
  // leader; require a good run of it so a plain .tap that happens to start with 0x55 is not taken.
  return image.size() >= 256 && image[0] == 0x55 && image[1] == 0x55 && image[2] == 0x55 &&
         image[3] == 0x55 && image[0x20] == 0x55;
}

std::vector<devices::TapeBlock> read_exelvision_k7(std::span<const std::uint8_t> image) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::TurboSpeedData;
  block.data.assign(image.begin(), image.end());
  block.initial_level = true;
  block.periods.reserve(image.size() * 8 * 4);
  for (const std::uint8_t byte : image) {
    for (int bit = 7; bit >= 0; --bit) {
      const int half = ((byte >> bit) & 1) != 0 ? kOneHalfPeriod : kZeroHalfPeriod;
      // Each bit is two cycles of the tone: four half-periods, toggling each time.
      for (int half_index = 0; half_index < 4; ++half_index) {
        block.add_period(half, (half_index % 2) == 0);
      }
    }
  }
  block.add_period(kZeroHalfPeriod, true); // a moment of the leader's level after the last byte
  return {std::move(block)};
}

std::optional<std::vector<std::uint8_t>> write_exelvision_k7(std::span<const devices::TapeBlock> blocks) {
  std::vector<std::uint8_t> result;
  for (const auto& block : blocks) {
    if (!block.recorded && !block.data.empty()) {
      result.insert(result.end(), block.data.begin(), block.data.end());
      continue;
    }
    if (block.recorded) {
      const auto runs = devices::tape_signal(std::vector<devices::TapeBlock>{block});
      std::size_t at = 0;
      std::vector<std::uint8_t> decoded;
      while (at + 3 < runs.size()) {
        const std::int64_t pair = runs[at].tstates + runs[at + 1].tstates;
        if (runs[at].level == runs[at + 1].level || pair < 1200 || pair > 4000) {
          return std::nullopt;
        }
        std::uint8_t byte = 0;
        for (int bit = 7; bit >= 0 && at + 3 < runs.size(); --bit) {
          const std::int64_t first = runs[at].tstates + runs[at + 1].tstates;
          const std::int64_t second = runs[at + 2].tstates + runs[at + 3].tstates;
          if (runs[at].level == runs[at + 1].level || runs[at + 2].level == runs[at + 3].level || first < 1200 ||
              first > 4000 || second < 1200 || second > 4000) {
            return std::nullopt;
          }
          if ((first < 2100) != (second < 2100)) {
            return std::nullopt;
          }
          if (first < 2100) {
            byte |= static_cast<std::uint8_t>(1 << bit);
          }
          at += 4;
        }
        decoded.push_back(byte);
      }
      if (at != runs.size() && at + 1 != runs.size()) {
        return std::nullopt;
      }
      result.insert(result.end(), decoded.begin(), decoded.end());
    } else {
      return std::nullopt;
    }
  }
  if (is_exelvision_k7(result)) {
    return result;
  }
  return std::nullopt;
}

} // namespace vitrine::cores::exl100
