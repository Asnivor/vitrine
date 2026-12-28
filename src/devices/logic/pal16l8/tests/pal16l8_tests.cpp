// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/logic/pal16l8/pal16l8.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Pal16l8;

TEST_CASE("PAL16L8: Amstrad 6128 MMR address and fields", "[pal16l8][amstradcpc][logic]") {
  Pal16l8 pal;
  CHECK(pal.mmr() == 0);
  CHECK(pal.bank() == 0);
  CHECK(pal.ram_config() == 0);

  CHECK_FALSE(pal.write(0x00));
  CHECK_FALSE(pal.write(0x7F));
  CHECK_FALSE(pal.write(0xBF));
  CHECK(pal.write(0xE5)); // D7/D6 select the MMR
  CHECK(pal.mmr() == 0xE5);
  CHECK(pal.bank() == 4);       // (0xE5 >> 3) & 7 = 28 & 7
  CHECK(pal.ram_config() == 5); // low three bits

  CHECK(pal.write(0xFF));
  CHECK(pal.bank() == 7);
  CHECK(pal.ram_config() == 7);
}

TEST_CASE("PAL16L8: reset and state reload", "[pal16l8][amstradcpc][logic][state]") {
  Pal16l8 a;
  REQUIRE(a.write(0xDB));
  CHECK(a.bank() == 3);
  CHECK(a.ram_config() == 3);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);
  a.reset();
  CHECK(a.mmr() == 0);

  Pal16l8 b;
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  CHECK(b.mmr() == 0xDB);
  CHECK(b.bank() == 3);
  CHECK(b.ram_config() == 3);
}
