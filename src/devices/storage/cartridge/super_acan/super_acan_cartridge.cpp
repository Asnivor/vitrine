// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/super_acan/super_acan_cartridge.h"

#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kMarkAt = 0x2000;
constexpr std::uint32_t kMark = 0xA5BBB36E;

// `turned` is 1 if the bytes of each word are changed over.
std::uint32_t long_at(std::span<const std::uint8_t> bytes, std::size_t place, std::size_t turned) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < sizeof(value); ++index) {
    value = value << 8 | bytes[(place + index) ^ turned];
  }
  return value;
}

bool starts(std::span<const std::uint8_t> start, std::size_t turned) {
  constexpr std::size_t kVectors = 8;
  constexpr std::uint32_t kRam = 0xFC0000, kTop = 0x1000000, kFirstChip = 0x200000;
  if (start.size() < kVectors) {
    return false;
  }
  const std::uint32_t stack = long_at(start, 0, turned);
  const std::uint32_t program = long_at(start, 4, turned);
  if (stack < kRam || stack >= kTop || program < kVectors || program >= kFirstChip || (stack | program) % 2 != 0) {
    return false;
  }
  return start.size() < kMarkAt + sizeof(kMark) || long_at(start, kMarkAt, turned) == kMark;
}

} // namespace

bool is_super_acan_cartridge(std::span<const std::uint8_t> start) { return starts(start, 0) || starts(start, 1); }

std::vector<std::uint8_t> super_acan_in_order(std::span<const std::uint8_t> image) {
  std::vector<std::uint8_t> rom(image.begin(), image.end());
  if (starts(image, 1)) {
    for (std::size_t place = 0; place + 1 < rom.size(); place += 2) {
      std::swap(rom[place], rom[place + 1]);
    }
  }
  return rom;
}

} // namespace vitrine::devices
