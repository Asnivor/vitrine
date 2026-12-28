// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Krzysztof Strzecha, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 galaxy.cpp (the .gal snapshots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/galaksija/galaksija_snapshot.h"

#include <cstddef>
#include <stdexcept>

namespace vitrine::devices {

namespace {

constexpr std::size_t kSize1 = 8268;
constexpr std::size_t kSize2 = 8244;
constexpr std::size_t kMemory1 = 0x084C;
constexpr std::size_t kMemory2 = 0x0834;
constexpr std::size_t kMemorySize = 0x1800;

} // namespace

bool is_galaksija_snapshot(std::span<const std::uint8_t> image) {
  return image.size() == kSize1 || image.size() == kSize2;
}

GalaksijaSnapshot read_galaksija_snapshot(std::span<const std::uint8_t> image) {
  if (!is_galaksija_snapshot(image)) {
    throw std::runtime_error("Not a Galaksija .gal snapshot (must be 8268 or 8244 bytes)");
  }
  const bool first = image.size() == kSize1;
  // the first layout keeps each register in 32 bits, the second in 16
  const std::size_t step = first ? 4 : 2;
  const auto word = [&](std::size_t index) {
    return static_cast<std::uint16_t>(image[index * step] | image[index * step + 1] << 8);
  };
  GalaksijaSnapshot s;
  auto& r = s.registers;
  r.af = word(0);
  r.bc = word(1);
  r.de = word(2);
  r.hl = word(3);
  r.ix = word(4);
  r.iy = word(5);
  r.pc = word(6);
  r.sp = word(7);
  r.af2 = word(8);
  r.bc2 = word(9);
  r.de2 = word(10);
  r.hl2 = word(11);
  if (first) {
    r.iff1 = image[0x30] != 0;
    r.iff2 = image[0x34] != 0;
    r.im = image[0x3C];
    r.i = image[0x40];
    r.r = static_cast<std::uint8_t>((image[0x44] & 0x7F) | (image[0x48] & 0x80));
  } else {
    r.iff1 = (image[0x18] & 0x01) != 0;
    r.im = image[0x18] >> 1 & 0x03;
    r.i = image[0x19];
    r.r = image[0x1A];
  }
  r.im = r.im <= 2 ? r.im : 0;
  s.memory = image.subspan(first ? kMemory1 : kMemory2, kMemorySize);
  return s;
}

} // namespace vitrine::devices
