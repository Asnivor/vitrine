// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Fabio Priuli, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/bus/a800/cart/{rom,bbsb,a5200_supercart}.cpp (what the boards answer
// with) Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own class, which tells the
// boards apart from a file's contents.

#include "cores/atari5200/cartridge.h"

#include <algorithm>
#include <bit>
#include <optional>
#include <stdexcept>

namespace vitrine::cores::atari5200 {
namespace {

constexpr std::size_t kHeader = 16; // of a CAR file: "CART", its type, a sum and four zeros
constexpr std::size_t kSmallest = 0x1000;
constexpr std::size_t kChip = 0x2000;
constexpr std::size_t kSixteen = 0x4000;
constexpr std::size_t kThirtyTwo = 0x8000;
constexpr std::size_t kBountyBob = 0xA000;
constexpr std::size_t kLargest = 0x80000;
constexpr std::uint16_t kUpperHalf = 0x8000;

[[nodiscard]] bool has_header(std::span<const std::uint8_t> file) {
  constexpr std::array<std::uint8_t, 4> kMark = {'C', 'A', 'R', 'T'};
  return file.size() > kHeader && std::ranges::equal(file.first(kMark.size()), kMark);
}
[[nodiscard]] std::span<const std::uint8_t> contents(std::span<const std::uint8_t> file) {
  return has_header(file) ? file.subspan(kHeader) : file;
}

// Which 16K board a CAR file names, if it is one.
[[nodiscard]] std::optional<bool> named_two_chips(std::span<const std::uint8_t> file) {
  constexpr std::size_t kType = 7;
  constexpr std::uint8_t kTwoChips = 6;
  constexpr std::uint8_t kOneChip = 16;
  if (!has_header(file) || (file[kType] != kTwoChips && file[kType] != kOneChip)) {
    return std::nullopt;
  }
  return file[kType] == kTwoChips;
}

// The address that the console's ROM jumps to: BFFEh, the last two bytes of a chip there.
[[nodiscard]] std::uint16_t start_of(std::span<const std::uint8_t> chip) {
  return static_cast<std::uint16_t>(chip[chip.size() - 2] | chip[chip.size() - 1] << 8);
}

// Two chips of 8K or one of 16K? A program that starts in the lower half needs the first chip there. One that starts in
// the upper half has its first instruction at one of two places, and only the right one makes sense.
[[nodiscard]] bool has_two_chips(std::span<const std::uint8_t> rom) {
  const std::uint16_t start = start_of(rom);
  if (start < kUpperHalf) {
    return true;
  }
  const auto begins = [](std::uint8_t opcode) {
    constexpr std::array<std::uint8_t, 11> kFirst = {0x78, 0xD8, 0x58, 0xA9, 0xA2, 0xA0, 0x20, 0x4C, 0x8D, 0x18, 0xEA};
    return std::ranges::find(kFirst, opcode) != kFirst.end();
  };
  return !begins(rom[start % kSixteen]) && begins(rom[kChip + start % kChip]);
}

[[nodiscard]] bool is_size(std::size_t size) {
  return size == kBountyBob || (std::has_single_bit(size) && size >= kSmallest && size <= kLargest);
}

} // namespace

void Cartridge::check(std::span<const std::uint8_t> file) {
  if (!is_size(contents(file).size())) {
    throw std::runtime_error("This isn't a cartridge for the 5200: they have 4K, 8K, 16K, 32K or 40K, and new ones 64K "
                             "to 512K.");
  }
}

void Cartridge::insert(std::span<const std::uint8_t> file) {
  const auto rom = contents(file);
  rom_.assign(rom.begin(), rom.end());
  if (rom_.empty()) {
    board_ = Board::None;
  } else if (rom_.size() == kBountyBob) {
    board_ = Board::BountyBob;
    fixed_first_ = start_of(std::span(rom_).last(kChip)) < kUpperHalf; // the last 8K don't say where to begin
  } else if (rom_.size() > kThirtyTwo) {
    board_ = Board::Super;
  } else if (rom_.size() == kThirtyTwo) {
    board_ = Board::Whole;
  } else if (rom_.size() == kSixteen && named_two_chips(file).value_or(has_two_chips(rom_))) {
    board_ = Board::TwoChips;
  } else {
    board_ = Board::OneChip;
  }
  switches_ = board_ == Board::BountyBob || board_ == Board::Super;
  reset();
}

void Cartridge::reset() {
  banks_ = {};
  if (board_ == Board::Super) {
    banks_[0] = static_cast<std::uint8_t>(rom_.size() / kThirtyTwo - 1); // the last one starts
  }
  map();
}

void Cartridge::map() {
  for (std::size_t window = 0; window < kWindows; ++window) {
    const std::size_t place = window * kWindow;
    const bool upper = window >= kWindows / 2;
    const std::uint8_t* rom = nullptr;
    switch (board_) {
    case Board::None:
      break;
    case Board::OneChip:
      rom = upper ? at(place) : nullptr;
      break;
    case Board::TwoChips:
      rom = at(place % kChip + (upper ? kChip : 0));
      break;
    case Board::Whole:
      rom = at(place);
      break;
    case Board::BountyBob: {
      const std::size_t fixed = fixed_first_ ? 0 : 4 * kChip;
      const std::size_t banked = fixed_first_ ? kChip : 0;
      if (upper) {
        rom = at(fixed + place % kChip);
      } else if (window < banks_.size()) {
        rom = at(banked + (window * 4 + banks_[window]) * kWindow);
      }
      break;
    }
    case Board::Super:
      rom = at(banks_[0] * kThirtyTwo + place);
      break;
    }
    windows_[window] = rom;
  }
}

void Cartridge::touch(std::uint16_t address) {
  const std::array<std::uint8_t, 2> before = banks_;
  if (board_ == Board::BountyBob) {
    // 4FF6h to 4FF9h choose the first window's bank, 5FF6h to 5FF9h the second's
    constexpr std::uint16_t kSwitch = 0xFF6;
    const std::size_t window = (address - kFirst) / kWindow;
    const std::uint16_t place = address % kWindow;
    if (window < banks_.size() && place >= kSwitch && place < kSwitch + 4) {
      banks_[window] = static_cast<std::uint8_t>(place - kSwitch);
    }
  } else if (address >= 0xBFC0 && address < 0xC000) {
    // A counter of four bits: BFD0h sets the lower two from A2 and A3, BFC0h the upper two, BFE0h all of them. The
    // console's ROM reads there at power on.
    const auto lines = static_cast<std::uint8_t>(address & 0x0C);
    const auto last = static_cast<std::uint8_t>(rom_.size() / kThirtyTwo - 1);
    std::uint8_t bank = banks_[0];
    if ((address & 0x20) != 0) {
      bank = last;
    } else if ((address & 0x10) != 0) {
      bank = static_cast<std::uint8_t>((bank & 0x0C) | lines >> 2);
    } else {
      bank = static_cast<std::uint8_t>((bank & 0x03) | lines);
    }
    banks_[0] = bank & last;
  }
  if (banks_ != before) {
    map();
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.sync_array("banks", std::span(banks_));
  if (archive.is_reading()) {
    banks_[0] &= 0x0F;
    banks_[1] &= 0x03;
    map();
  }
}

} // namespace vitrine::cores::atari5200
