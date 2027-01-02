// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/cartridge.h"

#include "devices/storage/cartridge/n64/n64_header.h"

namespace vitrine::cores::n64 {

bool Cartridge::load(std::span<const std::uint8_t> image) {
  const auto header = devices::n64_header(image);
  const int mask = header.byte_mask;
  if (mask < 0 || image.size() < 4096 || (image.size() & 3) != 0 || image.size() > 0xfc00000) {
    return false;
  }
  rom_.resize(image.size());
  for (std::size_t i = 0; i < image.size(); ++i) {
    rom_[i] = image[i ^ static_cast<std::size_t>(mask)];
  }
  region_ = header.pal() ? Region::Pal : header.country == 'B' ? Region::Mpal : Region::Ntsc;
  backup_ = backup_type(rom_);
  identify(header.pal());
  return true;
}

std::uint8_t Cartridge::seed() const {
  if (cic_ == 8303 || cic_ == 8401 || cic_ == 5167) {
    return 0xdd;
  }
  switch (cic_ % 100) {
  case 3:
    return 0x78;
  case 5:
    return 0x91;
  case 6:
    return 0x85;
  default:
    return 0x3f;
  }
}

} // namespace vitrine::cores::n64
