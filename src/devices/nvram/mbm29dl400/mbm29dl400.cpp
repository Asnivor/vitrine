// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ws/cartridge/flash.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/nvram/mbm29dl400/mbm29dl400.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

void Mbm29dl400::power_on() {
  unlocked_ = 0;
  identifies_ = programs_ = erases_ = quick_ = false;
}

std::uint8_t Mbm29dl400::read(std::uint32_t address, bool word) const {
  address &= kSize - 1;
  if (quick_) { // done, and the last bit it wrote
    return static_cast<std::uint8_t>((data_[address] & 0x80) | 0x04);
  }
  if (identifies_) {
    constexpr std::array<std::uint8_t, 4> kWho = {0x04, 0, 0x0C, 0x22}; // Fujitsu's, and 220Ch
    const std::uint32_t place = address & 0x1FFF;
    return place < kWho.size() && (word || (place & 1) == 0) ? kWho[place] : std::uint8_t{0};
  }
  return data_[address];
}

void Mbm29dl400::erase(std::uint32_t address) {
  constexpr std::array<std::uint32_t, 15> kSectors = {0x00000, 0x10000, 0x20000, 0x30000, 0x40000,
                                                      0x50000, 0x60000, 0x64000, 0x6C000, 0x6E000,
                                                      0x70000, 0x72000, 0x74000, 0x7C000, kSize};
  const auto* next = std::upper_bound(kSectors.data(), kSectors.data() + kSectors.size(), address);
  std::fill(data_.begin() + *(next - 1), data_.begin() + *next, std::uint8_t{0xFF});
}

void Mbm29dl400::write(std::uint32_t address, std::uint8_t value) {
  constexpr std::uint8_t kProgram = 0xA0, kIdentify = 0x90, kErase = 0x80, kQuick = 0x20, kReset = 0xF0;
  constexpr std::uint8_t kFirstKey = 0xAA, kSecondKey = 0x55, kAll = 0x10, kSector = 0x30;
  address &= kSize - 1;
  if (programs_) { // it only takes bits away
    data_[address] &= value;
    programs_ = false;
    return;
  }
  if (quick_) {
    programs_ = value == kProgram;
    quick_ = value != kIdentify; // which ends it here
    return;
  }
  const std::uint32_t place = address & 0xFFF;
  if (unlocked_ == 0) {
    if (value == kReset) {
      identifies_ = false;
    } else if (value == kFirstKey && place == 0xAAA) {
      unlocked_ = 1;
    }
    return;
  }
  if (unlocked_ == 1) {
    unlocked_ = value == kSecondKey && place == 0x555 ? 2 : 0;
    return;
  }
  unlocked_ = 0;
  if (erases_) {
    if (value == kAll) {
      std::ranges::fill(data_, std::uint8_t{0xFF});
    } else if (value == kSector) {
      erase(address);
    }
    erases_ = false;
  }
  switch (value) {
  case kReset:
    identifies_ = false;
    break;
  case kIdentify:
    identifies_ = true;
    break;
  case kProgram:
    programs_ = true;
    break;
  case kErase:
    erases_ = true;
    break;
  case kQuick:
    quick_ = true;
    break;
  default:
    break;
  }
}

void Mbm29dl400::sync_state(emu::StateArchive& archive) {
  archive.section("mbm29dl400", 1, [&] {
    archive.sync("unlocked", unlocked_);
    archive.sync("identifies", identifies_);
    archive.sync("programs", programs_);
    archive.sync("erases", erases_);
    archive.sync("quick", quick_);
  });
}

} // namespace vitrine::devices
