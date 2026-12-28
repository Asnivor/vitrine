// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/devices/bus/segaai/rom.cpp (the 256K card's banks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/segaai/card.h"

#include <algorithm>

namespace vitrine::cores::segaai {
namespace {

constexpr std::size_t kHalfWindow = 0x10000;
constexpr std::size_t kBankRegisters = 0xFFFE;

} // namespace

bool Card::is_card(std::span<const std::uint8_t> image) {
  static constexpr std::array<std::uint8_t, 4> kMark{0x00, 0x00, 0x55, 0xAA};
  return image.size() >= kSmallest && image.size() <= kLargest && std::equal(kMark.begin(), kMark.end(), image.begin());
}

std::uint8_t Card::read(std::size_t offset) const {
  std::size_t at = offset;
  if (banked()) {
    at = offset % kHalfWindow;
    const std::size_t page = at / kBank;
    if (page == 1 || page == 2) {
      at = banks_[page - 1] * kBank + at % kBank;
    } else if (page == 3) {
      return 0xFF;
    }
  }
  return at < rom_.size() ? rom_[at] : 0xFF;
}

// The two addresses before the banks' are written too, with 0 and sometimes 80: nobody knows what for.
void Card::write(std::size_t offset, std::uint8_t value) {
  const std::size_t at = offset % kHalfWindow;
  if (banked() && at >= kBankRegisters) {
    banks_[at - kBankRegisters] = static_cast<std::uint8_t>(value & 0x0F);
  }
}

void Card::sync_state(emu::StateArchive& archive) {
  archive.section("card", 1, [&] { archive.sync_array("banks", std::span(banks_)); });
}

} // namespace vitrine::cores::segaai
