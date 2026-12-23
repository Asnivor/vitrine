// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/timex_dck/dck.h"

#include <stdexcept>

namespace vitrine::devices {

std::vector<DckChunk> read_dck(std::span<const std::uint8_t> image) {
  constexpr std::uint8_t kChunks = 8;
  constexpr std::size_t kHeader = 1 + kChunks;
  if (image.size() < kHeader) {
    throw std::runtime_error("this is not a .dck cartridge (too short)");
  }
  std::vector<DckChunk> chunks;
  for (std::size_t at = 0; at + kHeader <= image.size();) {
    const auto header = image.subspan(at, kHeader);
    at += kHeader;
    for (std::uint8_t i = 0; i < kChunks; ++i) {
      const auto number = header[1u + i];
      if (number == 0) {
        continue;
      }
      if (number > static_cast<std::uint8_t>(DckChunk::Type::Ram)) {
        throw std::runtime_error("this is not a .dck cartridge (an unknown chunk type)");
      }
      auto& chunk = chunks.emplace_back(DckChunk{header[0], i, static_cast<DckChunk::Type>(number), {}});
      if (chunk.type != DckChunk::Type::EmptyRam) {
        if (at + kDckChunk > image.size()) {
          throw std::runtime_error("this .dck cartridge is truncated");
        }
        chunk.data = image.subspan(at, kDckChunk);
        at += kDckChunk;
      }
    }
  }
  return chunks;
}

} // namespace vitrine::devices
