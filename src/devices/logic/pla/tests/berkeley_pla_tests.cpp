// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/logic/pla/berkeley_pla.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

vitrine::devices::BerkeleyPla make(std::string_view text) {
  const std::vector<std::uint8_t> bytes(text.begin(), text.end());
  return vitrine::devices::BerkeleyPla(bytes);
}

} // namespace

TEST_CASE("PLA: matching terms are put together, the leftmost column is bit 0", "[pla]") {
  const auto pla = make("# a remark\n.i 3\n.o 4\n.p 3\n1-- 1000\n01- 0~10 # another\r\n--1 0001\n.e\n");
  CHECK(pla.inputs() == 3);
  CHECK(pla.outputs() == 4);
  CHECK(pla.terms() == 3);
  CHECK(pla.read(0) == 0);
  CHECK(pla.read(0b001) == 0b0001);
  CHECK(pla.read(0b010) == 0b0100);
  CHECK(pla.read(0b101) == 0b1001);
  CHECK(pla.read(0b011) == 0b0001);
}

TEST_CASE("PLA: what isn't one is refused", "[pla]") {
  CHECK_THROWS_AS(make(""), std::runtime_error);
  CHECK_THROWS_AS(make("01 1\n"), std::runtime_error);
  CHECK_THROWS_AS(make(".i 2\n.o 1\n011 1\n"), std::runtime_error);
  CHECK_THROWS_AS(make(".i 200\n.o 1\n"), std::runtime_error);
}
