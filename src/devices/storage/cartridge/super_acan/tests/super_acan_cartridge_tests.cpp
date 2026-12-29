// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/super_acan/super_acan_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

using vitrine::devices::is_super_acan_cartridge;
using vitrine::devices::super_acan_in_order;

TEST_CASE("Super A'Can cartridge: either order of its bytes", "[supracan]") {
  std::vector<std::uint8_t> rom(0x4000);
  std::ranges::copy(std::to_array<std::uint8_t>({0x00, 0xFC, 0xFE, 0x00, 0x00, 0x00, 0x0C, 0x4A}), rom.begin());
  CHECK_FALSE(is_super_acan_cartridge(rom)); // no mark
  CHECK(is_super_acan_cartridge(std::span(rom).first(0x1800)));
  std::ranges::copy(std::to_array<std::uint8_t>({0xA5, 0xBB, 0xB3, 0x6E}), rom.begin() + 0x2000);
  CHECK(is_super_acan_cartridge(rom));
  CHECK(super_acan_in_order(rom) == rom);
  auto turned = rom;
  for (std::size_t place = 0; place < turned.size(); place += 2) {
    std::swap(turned[place], turned[place + 1]);
  }
  CHECK(is_super_acan_cartridge(turned));
  CHECK(super_acan_in_order(turned) == rom);
  rom[1] = 0x10; // a stack that isn't in the RAM
  CHECK_FALSE(is_super_acan_cartridge(rom));
}
