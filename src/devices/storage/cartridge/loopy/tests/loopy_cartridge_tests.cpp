// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/loopy/loopy_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

std::vector<std::uint8_t> cartridge() {
  std::vector<std::uint8_t> rom(devices::kSmallestLoopyCartridge, 0xFF);
  constexpr std::uint8_t kHeader[] = {0x0E, 0,    0,    0x80, 0x0E, 0, 0x0F, 0xFE, 1, 2, 3,    4,
                                      0xFF, 0xFF, 0xFF, 0xFF, 2,    0, 0,    0,    2, 0, 0x7F, 0xFF};
  std::ranges::copy(kHeader, rom.begin());
  return rom;
}
std::vector<std::uint8_t> swapped(std::vector<std::uint8_t> rom) {
  for (std::size_t place = 0; place < rom.size(); place += 2) {
    std::swap(rom[place], rom[place + 1]);
  }
  return rom;
}

} // namespace

TEST_CASE("Loopy cartridge: known in both orders, and put right", "[loopy]") {
  const auto rom = cartridge();
  const auto other = swapped(rom);
  CHECK(devices::is_loopy_cartridge(rom));
  CHECK(devices::is_loopy_cartridge(other));
  CHECK_FALSE(devices::is_loopy_cartridge(std::span(rom).subspan(4)));
  CHECK_FALSE(devices::is_loopy_cartridge(std::span(rom).first(16)));
  CHECK(devices::loopy_in_order(rom) == rom);
  CHECK(devices::loopy_in_order(other) == rom);
  CHECK(devices::loopy_save_size(rom) == 0x8000);
}

TEST_CASE("Loopy cartridge: without a header its program tells the order", "[loopy]") {
  std::vector<std::uint8_t> rom(devices::kSmallestLoopyCartridge, 0xFF);
  rom[0x480] = 0;
  rom[0x481] = 0x0B;
  CHECK(devices::loopy_in_order(rom) == rom);
  CHECK(devices::loopy_in_order(swapped(rom)) == rom);
  CHECK(devices::loopy_save_size(rom) == 0x2000);
}
