// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/pce/pce_rom.cpp and pce_slot.cpp (the boards), BSD-3-Clause,
// licenses/MAME-pcengine-BSD-3-Clause.txt
#include "cores/pcengine/hucard.h"
#include "cores/pcengine/us_cards.h"

#include "common/sha1.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::pcengine {
namespace {
std::uint8_t reverse(std::uint8_t value) {
  int result = 0;
  for (int i = 0; i < 8; ++i) {
    result = result * 2 + (value & 1);
    value >>= 1;
  }
  return static_cast<std::uint8_t>(result);
}

// The reset vector must normally point back into the only mapped bank, MPR7.
// When both orders are plausible, prefer a conventional start-up instruction.
int likelihood(std::span<const std::uint8_t> image, bool reversed) {
  auto byte = [&](int offset) { return reversed ? reverse(image[offset]) : image[offset]; };
  int high = byte(0x1fff);
  if (high < 0xe0) {
    return 0;
  }
  switch (byte(((high & 31) << 8) | byte(0x1ffe))) {
  case 0x78:
  case 0xd4:
  case 0xa9:
  case 0xa2:
  case 0x4c:
  case 0x54:
  case 0xd8:
    return 3;
  case 0xff:
  case 0:
    return 1;
  default:
    return 2;
  }
}
} // namespace

void HuCard::insert(std::span<const std::uint8_t> image) {
  if (image.size() % 8192 == 512) {
    image = image.subspan(512);
  }
  rom_.assign(image.begin(), image.end());
  if (image.size() >= 8192 && likelihood(image, true) > likelihood(image, false)) {
    std::transform(rom_.begin(), rom_.end(), rom_.begin(), reverse);
  }
  // Board identities from the Populous and Tennokoe entries in MAME pce.xml.
  auto digest = sha1_hex(std::as_bytes(std::span(rom_)));
  usa_ = std::ranges::find(kUsCards, digest) != std::end(kUsCards);
  // Measured from the five dedicated SuperGrafx releases.
  constexpr std::string_view kSuperGrafx[] = {
      "66873b0e0cc699aa75daf06a3f74c0508037e605", // 1941
      "d876248ee1b80ad11633fd4be8aa21a187b52193", // Aldynes
      "edc8f7d2233c92ebd309ac804527c461851a4b63", // Battle Ace
      "cab9e4a1a8b6da07cc2c5cc35949928199a417ee", // Daimakaimura
      "5ed16565753c902e14da9a0c5361ef01fa74463b", // Granzort
  };
  supergrafx_ = std::ranges::find(kSuperGrafx, digest) != std::end(kSuperGrafx);
  if (digest == "4912ccc31bdd45ef9483ea345bbe4c4ff2d70779" || digest == "8e021703241c20ebd2a40ee55788c3a5fc4b8592") {
    select(Board::Populous);
  } else if (digest == "8ade1c698e0cb96ce3ed01986c7e5268aa5a1451") {
    select(Board::Tennokoe);
  } else {
    select(rom_.size() == kMaximum ? Board::Fighter : Board::Plain);
  }
}

void HuCard::select(Board board) {
  board_ = board;
  bank_ = 0;
  locked_ = true;
  dirty_ = false;
}

std::uint8_t HuCard::read(std::uint32_t address) const {
  if (address >= 0x100000 || rom_.empty()) {
    return 255;
  }
  if (address >= kWindow) {
    if (board_ == Board::Fighter) {
      return rom_[address + bank_ * kWindow];
    }
    if (board_ == Board::Tennokoe) {
      return !locked_ && address < 0x90000 ? ram_[kTennokoeBase + (address & 8191)] : 255;
    }
    if (board_ == Board::Populous && address < 0x88000) {
      return ram_[address & 32767];
    }
  }
  // A 384K board has two separate chip selects (MAME pce_slot.cpp).
  if (rom_.size() == 0x60000) {
    return rom_[address < kWindow ? address & 0x3ffff : 0x40000 + (address & 0x1ffff)];
  }
  // The smaller chip of an uneven pair repeats to fill the upper half.
  auto size = static_cast<std::uint32_t>(rom_.size());
  address &= std::bit_ceil(size) - 1;
  while (address >= size) {
    address -= std::bit_floor(address ^ (size - 1));
  }
  return rom_[address];
}

void HuCard::write(std::uint32_t address, std::uint8_t value) {
  if (board_ == Board::Fighter && (address & ~3u) == 0x1ff0) {
    bank_ = address & 3;
  }
  if (board_ == Board::Tennokoe && (address >> 16) == 15) {
    locked_ = value == 0; // Unconfirmed unlock protocol, as in MAME pce_rom.cpp.
  }
  if (board_ == Board::Tennokoe && !locked_ && (address >> 16) == 8) {
    ram_[kTennokoeBase + (address & 8191)] = value;
    dirty_ = true;
  }
  if (board_ == Board::Populous && address >= kWindow && address < 0x88000) {
    ram_[address & 32767] = value;
    dirty_ = true;
  }
}
} // namespace vitrine::cores::pcengine
