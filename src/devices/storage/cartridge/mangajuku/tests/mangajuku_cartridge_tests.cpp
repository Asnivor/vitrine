// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/mangajuku/mangajuku_cartridge.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

using vitrine::devices::mangajuku_cartridge;
using vitrine::devices::MangajukuCartridge;

TEST_CASE("Mangajuku cartridges: games and pictures", "[mangajuku_cartridge]") {
  std::vector<std::uint8_t> game(48, 0xFF);
  game[0] = 0;
  game[1] = 0x50;
  game[0x20] = 0x02;
  game[0x21] = 0x20;
  CHECK(mangajuku_cartridge(game, 0x20000) == MangajukuCartridge::Game);
  CHECK(mangajuku_cartridge(game, 0x20001) == MangajukuCartridge::None);
  game[0x10] = 0;
  CHECK(mangajuku_cartridge(game, 0x20000) == MangajukuCartridge::None);

  std::vector<std::uint8_t> design(48, 0);
  const std::array<std::uint8_t, 20> table = {0,    0,    0xD3, 0x80, 0,    0,    0xF1, 0x24, 0,    0,
                                              0xF1, 0x42, 3,    0,    0xC8, 0x34, 1,    0,    0x80, 0};
  std::ranges::copy(table, design.begin());
  CHECK(mangajuku_cartridge(design, 0x20000) == MangajukuCartridge::Design);
  CHECK(mangajuku_cartridge(design, 0x18000) == MangajukuCartridge::None); // there is no window 3
  CHECK(mangajuku_cartridge(std::vector<std::uint8_t>(48, 0), 0x20000) == MangajukuCartridge::None);
  CHECK(mangajuku_cartridge({}, 0) == MangajukuCartridge::None);
}
