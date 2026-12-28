// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/ngp/cartridge/flash.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/nvram/ngp_flash/ngp_flash.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSector = 0x10000;
constexpr std::uint8_t kErased = 0xFF;

} // namespace

void NgpFlash::set_data(std::span<std::uint8_t> data) {
  if (!data.empty() && data.size() != kSmallest && data.size() != kMiddle && data.size() != kLargest) {
    throw std::invalid_argument("a Neo Geo Pocket's flash chip has 512K, 1M or 2M");
  }
  data_ = data;
  locked_ = 0;
  power_on();
}

void NgpFlash::power_on() {
  mode_ = Mode::Read;
  keys_ = 0;
}

NgpFlash::Sector NgpFlash::sector_of(std::uint32_t address) const {
  const std::size_t at = address & (data_.size() - 1);
  const std::size_t last = data_.size() - kSector;
  const auto number = static_cast<unsigned>(at / kSector);
  if (at < last) {
    return {at & ~(kSector - 1), kSector, number};
  }
  constexpr std::array<std::size_t, 4> kParts = {0x8000, 0x2000, 0x2000, 0x4000};
  Sector sector{last, kParts[0], number};
  for (std::size_t part = 0; at >= sector.start + sector.size; ++part) {
    sector = {sector.start + sector.size, kParts[(part + 1) & 3], sector.number + 1};
  }
  return sector;
}

std::uint8_t NgpFlash::look(std::uint32_t address) const {
  if (data_.empty()) {
    return 0;
  }
  switch (mode_) {
  case Mode::Identify: {
    constexpr std::uint32_t kWindow = 0x3FFF;
    constexpr std::uint8_t kMaker = 0x98; // Toshiba
    const auto device = static_cast<std::uint8_t>(data_.size() == kSmallest ? 0xAB
                                                  : data_.size() == kMiddle ? 0x2C
                                                                            : 0x2F);
    const std::array<std::uint8_t, 4> answers = {kMaker, device, 0x02, 0x80};
    const std::uint32_t at = address & kWindow;
    return at < answers.size() ? answers[at] : kErased;
  }
  case Mode::Erased:
    return kErased;
  default:
    return data_[address & (data_.size() - 1)];
  }
}

std::uint8_t NgpFlash::read(std::uint32_t address) {
  const std::uint8_t value = look(address);
  if (mode_ == Mode::Erased) { // it says once that it is ready
    power_on();
  }
  return value;
}

void NgpFlash::write(std::uint32_t address, std::uint8_t value) {
  constexpr std::uint8_t kReset = 0xF0;
  if (data_.empty()) {
    return;
  }
  if (mode_ == Mode::Program) {
    if (!locked(sector_of(address))) {
      data_[address & (data_.size() - 1)] &= value;
    }
    return power_on();
  }
  if (value == kReset) {
    return power_on();
  }
  command(address, value);
}

// AAh at 5555h, 55h at 2AAAh and the command at 5555h. Erasing and locking take the first two again and then a sector.
void NgpFlash::command(std::uint32_t address, std::uint8_t value) {
  constexpr std::uint32_t kPlaces = 0x7FFF, kFirst = 0x5555, kSecond = 0x2AAA;
  constexpr std::uint8_t kErase = 0x80, kIdentify = 0x90, kLock = 0x9A, kProgram = 0xA0;
  constexpr std::uint8_t kWhole = 0x10, kOneSector = 0x30;
  const std::uint32_t place = address & kPlaces;
  switch (keys_) {
  case 0:
  case 3:
    if (place == kFirst && value == 0xAA) {
      ++keys_;
      return;
    }
    break;
  case 1:
  case 4:
    if (place == kSecond && value == 0x55) {
      ++keys_;
      return;
    }
    break;
  case 2:
    if (place != kFirst) {
      break;
    }
    if (value == kErase || value == kLock) {
      ++keys_;
      return;
    }
    if (value == kIdentify || value == kProgram) {
      mode_ = value == kIdentify ? Mode::Identify : Mode::Program;
      keys_ = 0;
      return;
    }
    break;
  default:
    if (value == kWhole && place == kFirst) {
      for (std::size_t at = 0; at < data_.size(); at += sector_of(static_cast<std::uint32_t>(at)).size) {
        erase(static_cast<std::uint32_t>(at));
      }
      return;
    }
    if (value == kOneSector) {
      return erase(address);
    }
    if (value == kLock) {
      locked_ |= std::uint64_t{1} << sector_of(address).number;
    }
    break;
  }
  power_on();
}

void NgpFlash::erase(std::uint32_t address) {
  const Sector sector = sector_of(address);
  if (!locked(sector)) {
    std::ranges::fill(data_.subspan(sector.start, sector.size), kErased);
  }
  mode_ = Mode::Erased;
  keys_ = 0;
}

void NgpFlash::sync_state(emu::StateArchive& archive) {
  auto mode = static_cast<std::uint8_t>(mode_);
  archive.sync("mode", mode);
  mode_ = static_cast<Mode>(mode & 3);
  archive.sync("keys", keys_);
  archive.sync("locked", locked_);
}

} // namespace vitrine::devices
