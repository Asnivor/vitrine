// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The banks and the tape socket's addresses are those of MAME's src/devices/bus/astrocde/rom.cpp (BSD-3-Clause, Fabio
// Priuli).

#include "cores/astrocade/cartridge.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::cores::astrocade {
namespace {

constexpr std::size_t kBank = 0x1000;
constexpr std::size_t kSmallBoard = 0x40000;
constexpr std::size_t kLargeBoard = 0x80000;
constexpr std::size_t kSmallSelector = 0x1FC0; // its last 64 addresses, one for each bank
constexpr std::size_t kLargeSelector = 0x1F80; // its last 128

// AstroBASIC's 4K, by its jump from the menu: the same code in 8K has a game after it, and no socket.
constexpr std::array<std::uint8_t, 3> kAstroBasic = {0xC3, 0xF7, 0x24};
constexpr std::size_t kAstroBasicSize = 0x1000;

} // namespace

void Cartridge::check(std::span<const std::uint8_t> image) {
  const bool plain = !image.empty() && image.size() <= kWindow;
  if (!plain && image.size() != kSmallBoard && image.size() != kLargeBoard) {
    throw std::runtime_error("An Astrocade cartridge has up to 8K, or 256K or 512K.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> image) {
  rom_.assign(image.begin(), image.end());
  bank_ = 0;
  selector_ = kWindow;
  if (rom_.size() == kSmallBoard) {
    selector_ = kSmallSelector;
  } else if (rom_.size() == kLargeBoard) {
    selector_ = kLargeSelector;
  }
  tape_socket_ = rom_.size() == kAstroBasicSize && std::equal(kAstroBasic.begin(), kAstroBasic.end(), rom_.begin());
}

std::uint8_t Cartridge::peek(std::size_t offset) const {
  std::size_t at = offset;
  if (selector_ != kWindow) {
    at = offset < kBank ? rom_.size() - kBank + offset : bank_ * kBank + (offset - kBank);
  }
  return at < rom_.size() ? rom_[at] : 0xFF;
}

std::uint8_t Cartridge::read(std::size_t offset) {
  if (offset >= selector_) {
    bank_ = static_cast<std::uint8_t>(offset - selector_);
    return bank_;
  }
  return peek(offset);
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("astrocade_cartridge", 1, [&] { archive.sync("bank", bank_); });
}

} // namespace vitrine::cores::astrocade
