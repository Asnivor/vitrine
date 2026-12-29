// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace vitrine::cores::zx81 {

// A .P or .81 begins at VERSN (&4009), so a cassette filename goes before it.
// `name`: that filename's codes, the last with bit 7 set.
inline devices::TapeBlock program_tape(std::span<const std::uint8_t> image, std::span<const std::uint8_t> name = {}) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::GeneralizedData;
  if (image.size() < 9 || image.size() > 0xBFF7) {
    throw std::runtime_error("Invalid ZX81 program image");
  }
  if (name.empty()) {
    block.data.push_back(0xB5); // "P", with the filename terminator set
  } else {
    block.data.assign(name.begin(), name.end());
  }
  block.data.insert(block.data.end(), image.begin(), image.end());
  block.add_info(devices::TapeInfo::DataBytes, std::to_string(image.size()));
  block.add_period(3'500'000, false);
  // SAVE writes four or nine positive pulses per bit, MSB first, with a quiet gap.
  // The nominal periods are 150 us per half-pulse and 1300 us between bursts.
  for (const auto byte : block.data) {
    for (int bit = 7; bit >= 0; --bit) {
      const int pulses = (byte & (1 << bit)) ? 9 : 4;
      for (int p = 0; p < pulses; ++p) {
        block.add_period(525, true);
        block.add_period(p + 1 == pulses ? 4550 : 525, false);
      }
    }
  }
  block.add_period(3'500'000, false);
  return block;
}

// A .P81 keeps the name in front, as the tape does.
inline devices::TapeBlock named_program_tape(std::span<const std::uint8_t> image) {
  std::size_t end = 0;
  while (end < image.size() && end < 128 && (image[end] & 0x80) == 0) {
    ++end;
  }
  if (end + 1 >= image.size() || end == 128) {
    throw std::runtime_error("Invalid ZX81 program image");
  }
  return program_tape(image.subspan(end + 1), image.first(end + 1));
}

} // namespace vitrine::cores::zx81
