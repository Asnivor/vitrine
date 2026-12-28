// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Kevin Thacker, Robbbert
// Derived from: MAME @ db241df3f0 src/mame/exidy/sorcerer_m.cpp (the .snp snapshots)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/sorcerer/sorcerer_snapshot.h"

#include <cstddef>
#include <stdexcept>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeader = 28;

} // namespace

bool is_sorcerer_snapshot(std::span<const std::uint8_t> image) { return image.size() == kHeader + 0x10000; }

SorcererSnapshot read_sorcerer_snapshot(std::span<const std::uint8_t> image) {
  if (!is_sorcerer_snapshot(image)) {
    throw std::runtime_error("this is not a Sorcerer snapshot");
  }
  const auto word = [&](std::size_t at) { return static_cast<std::uint16_t>(image[at] | image[at + 1] << 8); };
  SorcererSnapshot s;
  auto& r = s.registers;
  r.i = image[0];
  r.hl2 = word(1);
  r.de2 = word(3);
  r.bc2 = word(5);
  r.af2 = word(7);
  r.hl = word(9);
  r.de = word(11);
  r.bc = word(13);
  r.iy = word(15);
  r.ix = word(17);
  r.iff1 = (image[19] & 0x02) != 0;
  r.iff2 = (image[19] & 0x04) != 0;
  r.r = image[20];
  r.af = word(21);
  r.sp = word(23);
  r.im = image[25] <= 2 ? image[25] : 0;
  r.pc = word(26);
  s.memory = image.subspan(kHeader);
  return s;
}

} // namespace vitrine::devices
