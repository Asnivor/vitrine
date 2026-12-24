// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The cartridges' boards follow MAME's src/devices/bus/apf/rom.cpp (BSD-3-Clause, Fabio Priuli).

#include "cores/apf/cartridge.h"

#include <stdexcept>

namespace vitrine::cores::apf {
namespace {

constexpr std::uint8_t kNothing = 0xFF;
constexpr std::uint8_t kSignature = 0xBB; // the first byte of every cartridge at 8000h, which the console looks for
constexpr std::uint16_t kRam = 0x9800;
constexpr std::size_t kSmallGame = 0x1000;
constexpr std::size_t kGameWithRam = 0x1800;
constexpr std::size_t kBasic = 0x3000;         // 4K and 8K
constexpr std::size_t kExtendedBasic = 0x3800; // 6K and 8K

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  const bool plain = !image.empty() && image.size() <= kHighSize;
  if (!plain && image.size() != kBasic && image.size() != kExtendedBasic) {
    throw std::runtime_error("Not an APF cartridge: one has up to 8K, and BASIC 12K or 14K.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  low_.clear();
  high_.clear();
  auto high = image;
  if (image.size() > kHighSize) {
    // BASIC's two parts, in either order
    const std::size_t low_size = image.size() - kHighSize;
    const bool high_first = image.front() == kSignature;
    const auto low = high_first ? image.subspan(kHighSize) : image.first(low_size);
    high = high_first ? image.first(kHighSize) : image.subspan(low_size);
    low_.assign(low.begin(), low.end());
    low_.resize(kLowSize, kNothing);
  }
  high_.assign(high.begin(), high.end());
  high_.resize(kHighSize, kNothing);
  has_ram_ = image.size() > kSmallGame && image.size() <= kGameWithRam;
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  if (address < kHigh) {
    return low_.empty() ? kNothing : low_[static_cast<std::size_t>(address - kLow)];
  }
  if (has_ram_ && address >= kRam) {
    const auto offset = static_cast<std::size_t>(address - kRam);
    return offset < ram_.size() ? ram_[offset] : kNothing;
  }
  return high_[static_cast<std::size_t>(address - kHigh)];
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  if (!has_ram_ || address < kRam) {
    return;
  }
  const auto offset = static_cast<std::size_t>(address - kRam);
  if (offset < ram_.size()) {
    ram_[offset] = value;
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("apf_cartridge", 1, [&] { archive.sync_array("ram", std::span(ram_)); });
}

} // namespace vitrine::cores::apf
