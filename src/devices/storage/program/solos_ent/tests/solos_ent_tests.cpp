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

TEST_CASE("ENT: every cut prefix is refused or gives usable parts", "[solos_ent][damage]") {
  const std::string valid = "ENTER 0100\r\n0100: 21 00 CC\r\n0200: C9 /\r\n";
  for (std::size_t length = 0; length <= 300; ++length) {
    INFO(length);
    if (length > valid.size()) {
      continue;
    }
    std::optional<std::vector<vitrine::devices::EntPart>> parts;
    REQUIRE_NOTHROW(parts = read(valid.substr(0, length)));
    if (parts) {
      REQUIRE_FALSE(parts->empty());
      for (const auto& part : *parts) {
        CHECK(part.address <= 0xFFFF);
      }
    }
  }
}

TEST_CASE("ENT: zero, FF and empty input is refused", "[solos_ent][damage]") {
  CHECK_FALSE(read("").has_value());
  CHECK_FALSE(read(std::string(300, '\0')).has_value());
  CHECK_FALSE(read(std::string(300, static_cast<char>(0xFF))).has_value());
}

TEST_CASE("ENT: zero and maximum hexadecimal addresses are handled", "[solos_ent][damage]") {
  const auto zero = read("ENTER 0000\n0000: 00 /\n");
  REQUIRE(zero.has_value());
  REQUIRE(zero->size() == 1);
  CHECK((*zero)[0].address == 0x0000);
  CHECK((*zero)[0].bytes == std::vector<std::uint8_t>{0x00});

  const auto maximum = read("ENTER FFFF\nFFFF: FF /\n");
  REQUIRE(maximum.has_value());
  REQUIRE(maximum->size() == 1);
  CHECK((*maximum)[0].address == 0xFFFF);
  CHECK((*maximum)[0].bytes == std::vector<std::uint8_t>{0xFF});

  CHECK_FALSE(read("ENTER 00000\n0000: 00 /\n").has_value());
  CHECK_FALSE(read("ENTER 0000\n10000: 00 /\n").has_value());
  CHECK_FALSE(read("ENTER 0000\n: FF /\n").has_value());
}

TEST_CASE("ENT: long words and repeated colon damage is refused", "[solos_ent][damage]") {
  CHECK_FALSE(read("ENTER 0100\n" + std::string(300, 'A') + "\n").has_value());
  CHECK_FALSE(read("ENTER 0100\n0100:: FF /\n").has_value());
  CHECK_FALSE(read("ENTER 0100\n0100: XYZ /\n").has_value());
}
