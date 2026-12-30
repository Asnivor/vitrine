// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Barry Rodewald
// Derived from: MAME @ db241df3f0 src/lib/formats/fm7_cas.cpp (T77 signature, levels and sample rate)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/t77/t77.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {

std::vector<TapeBlock> read_t77(std::span<const std::uint8_t> image) {
  constexpr std::string_view kHeader = "XM7 TAPE IMAGE 0";
  constexpr int kRate = 110250;
  constexpr int kDeckClock = 3'500'000;
  if (image.size() < kHeader.size() || image.size() % 2 != 0 ||
      !std::equal(kHeader.begin(), kHeader.end(), image.begin())) {
    throw TapeFormatError("Invalid T77 header or incomplete sample.");
  }
  std::vector<TapeBlock> result(1);
  auto& signal = result.front();
  signal.type = TapeBlockType::DirectRecording;
  std::int64_t remainder = 0;
  for (auto offset = kHeader.size(); offset < image.size(); offset += 2) {
    const int word = image[offset] * 256 + image[offset + 1];
    const int samples = word & 0x7FFF;
    if (samples == 0) {
      continue;
    }
    const bool high = (word & 0x8000) != 0;
    if (signal.periods.empty()) {
      signal.initial_level = high;
    }
    // Carry fractional T-states between edges to preserve the full duration.
    remainder += static_cast<std::int64_t>(samples) * kDeckClock;
    signal.add_period(static_cast<int>(remainder / kRate), high);
    remainder %= kRate;
  }
  if (signal.periods.empty()) {
    throw TapeFormatError("The T77 tape contains no signal.");
  }
  return result;
}
} // namespace vitrine::devices
