// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/solos_ent/solos_ent.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace {

auto read(const std::string& text) {
  return vitrine::devices::read_solos_ent(std::vector<std::uint8_t>(text.begin(), text.end()));
}

} // namespace

TEST_CASE("ENT: the bytes and where they go", "[solos_ent]") {
  const auto parts = read("ENTER 0100\r\n0100: 21 00 CC\r\n0103: 36 41\r\n0200: C9 /\r\nEX 0100\r\n");
  REQUIRE(parts.has_value());
  REQUIRE(parts->size() == 2);
  CHECK((*parts)[0].address == 0x0100);
  CHECK((*parts)[0].bytes == std::vector<std::uint8_t>{0x21, 0x00, 0xCC, 0x36, 0x41});
  CHECK((*parts)[1].address == 0x0200);
  CHECK((*parts)[1].bytes == std::vector<std::uint8_t>{0xC9});
}

TEST_CASE("ENT: other texts are refused", "[solos_ent]") {
  CHECK_FALSE(read("").has_value());
  CHECK_FALSE(read("ENTER").has_value());
  CHECK_FALSE(read("ENTER 0100\n/\n").has_value());
  CHECK_FALSE(read("ENTER 0100\nhello\n").has_value());
  CHECK_FALSE(read("SVT1: 0100\n").has_value());
}
