// SPDX-License-Identifier: MIT
// Copyright (c) 2020 Themaister
// Derived from: parallel-rdp @ 1cecd042b2619bc505c12bfdc713808386f2b54d parallel-rdp/shaders/{z_encode,depth_test}.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>

namespace vitrine::devices::n64_rdp {

constexpr unsigned compress_z(unsigned z) {
  const auto exponent = std::min(7u, 18u - std::bit_width(0x3ffffu - z));
  const auto shift = 6 - std::min(exponent, 6u);
  return (exponent << 11) | ((z >> shift) & 2047);
}

constexpr unsigned expand_z(unsigned code) {
  const auto exponent = (code >> 11) & 7;
  const auto shift = 6 - std::min(exponent, 6u);
  return 0x40000 - (0x40000 >> exponent) + ((code & 2047) << shift);
}

// Packed as a halfword followed by the two hidden bits. Z uses the
// upper 14 bits and the exponent of the depth slope takes the rest.
constexpr unsigned pack_depth(unsigned z, unsigned dz) {
  return (compress_z(z) << 4) | (std::bit_width(dz | 1u) - 1);
}

inline bool depth_test(unsigned mode, unsigned z, unsigned dz, unsigned stored, unsigned memory_coverage,
                       unsigned& coverage) {
  const auto memory_z = expand_z(stored >> 4);
  const bool maximum = memory_z == 0x3ffff;
  const bool in_front = z < memory_z;
  if (mode == 2) {
    return maximum || in_front;
  }
  const auto precision = (stored >> 15) & 7;
  auto memory_dz = 1u << (stored & 15);
  const bool coplanar = precision < 3 && memory_dz == 32768;
  if (precision < 3) {
    memory_dz = coplanar ? 65535 : std::max(memory_dz * 2, 16u >> precision);
  }
  const auto slope = std::bit_floor(dz | memory_dz);
  const bool farther = coplanar || z + slope * 8 >= memory_z;
  const bool nearer = coplanar || z <= memory_z + slope * 8;
  if (mode == 3) {
    return farther && nearer && !maximum;
  }
  const bool overflow = coverage + memory_coverage >= 8;
  if (mode == 1 && in_front && farther && overflow) {
    const auto shift = std::bit_width(slope) - 1;
    const auto fraction = ((memory_z >> shift) - (z >> shift)) & 15;
    coverage = std::min(8u, (fraction * coverage) >> 3);
    return true;
  }
  return maximum || (overflow ? in_front : nearer);
}

} // namespace vitrine::devices::n64_rdp
