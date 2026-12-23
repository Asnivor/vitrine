// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_media.h"

#include <algorithm>

namespace vitrine::cores::amiga {

std::vector<std::uint8_t> eadf_from_flux(const devices::FluxDisk& disk) {
  constexpr int kBlankBytes = 12668; // a DD track's length in vAmiga, for tracks missing from the image
  const int tracks = std::clamp(disk.cylinders() * 2, 160, 168);
  std::vector<std::vector<std::uint8_t>> bits(static_cast<std::size_t>(tracks));
  std::vector<std::uint32_t> counts(static_cast<std::size_t>(tracks));
  for (int index = 0; index < tracks; ++index) {
    auto& out = bits[static_cast<std::size_t>(index)];
    const auto track = disk.track(index / 2, index % 2);
    if (!track || track->cell_count() == 0) {
      // An unformatted track (an IPF's "noise" density) reads as noise, as vAmiga fills its own blank tracks; a fixed
      // seed per track keeps it the same on every run and platform. Some loaders check that such a track holds no
      // sectors, or no regular pattern.
      devices::WeakBitRng noise(0x414D4947'41000000ull + static_cast<std::uint64_t>(index));
      out.resize(kBlankBytes);
      for (auto& byte : out) {
        byte = static_cast<std::uint8_t>(noise.next(256));
      }
      counts[static_cast<std::size_t>(index)] = kBlankBytes * 8;
      continue;
    }
    const int cells = track->cell_count();
    out.assign(static_cast<std::size_t>((cells + 15) / 16 * 2), 0); // stored lengths are even
    for (int cell = 0; cell < cells; ++cell) {
      if (track->cell(cell)) {
        out[static_cast<std::size_t>(cell >> 3)] |= static_cast<std::uint8_t>(0x80 >> (cell & 7));
      }
    }
    counts[static_cast<std::size_t>(index)] = static_cast<std::uint32_t>(cells);
  }
  std::vector<std::uint8_t> image{'U', 'A', 'E', '-', '1', 'A', 'D', 'F', 0, 0};
  const auto put16 = [&](std::uint32_t value) {
    image.push_back(static_cast<std::uint8_t>(value >> 8));
    image.push_back(static_cast<std::uint8_t>(value));
  };
  const auto put32 = [&](std::uint32_t value) {
    put16(value >> 16);
    put16(value & 0xFFFF);
  };
  put16(static_cast<std::uint32_t>(tracks));
  for (int index = 0; index < tracks; ++index) {
    put16(0);
    put16(1);
    put32(static_cast<std::uint32_t>(bits[static_cast<std::size_t>(index)].size()));
    put32(counts[static_cast<std::size_t>(index)]);
  }
  for (const auto& track : bits) {
    image.insert(image.end(), track.begin(), track.end());
  }
  return image;
}

} // namespace vitrine::cores::amiga
