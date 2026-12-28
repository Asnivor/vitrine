// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa mia/Database/Super Famicom Boards.bml, ares/sfc/memory/ (where everything lies)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/snes/cartridge.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::snes {

namespace {

// Takes the lines in `left_out` out of an address.
std::uint32_t reduced(std::uint32_t address, std::uint32_t left_out) {
  while (left_out != 0) {
    const std::uint32_t below = (left_out & (~left_out + 1U)) - 1;
    address = (address >> 1 & ~below) | (address & below);
    left_out = (left_out & (left_out - 1)) >> 1;
  }
  return address;
}

} // namespace

std::size_t mirrored(std::size_t address, std::size_t size) {
  if (size == 0) {
    return 0;
  }
  std::size_t base = 0;
  while (address >= size) {
    const std::size_t line = std::bit_floor(address); // the uppermost that is on
    address -= line;
    if (size > line) {
      size -= line;
      base += line;
    }
  }
  return base + address;
}

Cartridge::Cartridge() = default;

void Cartridge::insert(std::span<const std::uint8_t> image) {
  pages_.fill({});
  ram_.clear();
  header_ = {};
  image = without_copier(image);
  rom_.assign(image.begin(), image.end());
  if (rom_.empty()) {
    return;
  }
  rom_.resize((rom_.size() + kPageSize - 1) / kPageSize * kPageSize); // whole pages
  header_ = read_header(rom_);
  ram_.assign(header_.ram, 0);
  lay_out();
}

void Cartridge::power_on() {
  if (!header_.battery) {
    std::ranges::fill(ram_, std::uint8_t{0});
  }
}

void Cartridge::map(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out,
                    std::size_t base) {
  if (memory.size() <= base) {
    return;
  }
  const std::size_t size = memory.size() - base;
  const auto mask = static_cast<std::uint16_t>(std::min(std::bit_floor(size), kPageSize) - 1);
  for (unsigned bank = range.first; bank <= range.last; ++bank) {
    for (std::uint32_t low = range.low; low < range.high; low += kPageSize) {
      const std::uint32_t address = bank << 16 | low;
      const std::size_t place = base + mirrored(reduced(address, left_out), size);
      pages_[address / kPageSize] = {memory.data() + place, mask, writable};
    }
  }
}

void Cartridge::map_twice(std::span<std::uint8_t> memory, bool writable, Range range, std::uint32_t left_out) {
  map(memory, writable, range, left_out);
  range.first |= 0x80;
  range.last |= 0x80;
  map(memory, writable, range, left_out);
}

void Cartridge::lay_out() {
  constexpr std::uint32_t kHalves = 0x8000; // only the banks' upper halves are used
  constexpr std::size_t kFar = 0x400000;
  switch (header_.map) {
  case Map::Lo:
    map_twice(rom_, false, {0x00, 0x7D, 0x8000, 0x10000}, kHalves);
    map(rom_, false, {0xFE, 0xFF, 0x8000, 0x10000}, kHalves);
    break;
  case Map::Hi:
    map_twice(rom_, false, {0x00, 0x3F, 0x8000, 0x10000}, 0);
    map_twice(rom_, false, {0x40, 0x7D, 0x0000, 0x10000}, 0);
    map(rom_, false, {0xFE, 0xFF, 0x0000, 0x10000}, 0);
    break;
  case Map::ExLo:
    map(rom_, false, {0x00, 0x7D, 0x8000, 0x10000}, 0x800000 | kHalves, kFar);
    map(rom_, false, {0x80, 0xFF, 0x8000, 0x10000}, 0x800000 | kHalves);
    break;
  case Map::ExHi:
    map(rom_, false, {0x00, 0x3F, 0x8000, 0x10000}, 0, kFar);
    map(rom_, false, {0x40, 0x7D, 0x0000, 0x10000}, 0, kFar);
    map(rom_, false, {0x80, 0xBF, 0x8000, 0x10000}, 0xC00000);
    map(rom_, false, {0xC0, 0xFF, 0x0000, 0x10000}, 0xC00000);
    break;
  }
  lay_out_ram();
}

void Cartridge::lay_out_ram() {
  constexpr std::size_t kSmallRom = 0x200000;
  if (header_.map == Map::Hi || header_.map == Map::ExHi) {
    map_twice(ram_, true, {0x20, 0x3F, 0x6000, 0x8000}, 0xE000);
    return;
  }
  // Up to 2M of ROM the RAM has these banks for itself.
  const unsigned high = header_.map == Map::Lo && rom_.size() <= kSmallRom ? 0x10000U : 0x8000U;
  map_twice(ram_, true, {0x70, 0x7D, 0x0000, high}, 0x8000);
  map(ram_, true, {0xFE, 0xFF, 0x0000, high}, 0x8000);
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] { archive.sync_array("ram", std::span(ram_)); });
}

} // namespace vitrine::cores::snes
