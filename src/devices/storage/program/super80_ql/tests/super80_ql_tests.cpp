// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/super80_ql/super80_ql.h"

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Super-80 quickload: name, address and memory image", "[super80_ql]") {
  std::vector<std::uint8_t> file{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'H',  'I', 0x1A,
                                 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x10, 0x20, 0x30};

  REQUIRE(is_super80_quickload(file));
  const auto image = read_super80_quickload(file);
  CHECK(image.name == "HI");
  REQUIRE(image.memory.size() == 3);
  CHECK(image.memory == std::vector<std::uint8_t>{0x10, 0x20, 0x30});
}

TEST_CASE("Super-80 quickload: malformed images are refused", "[super80_ql]") {
  std::vector<std::uint8_t> empty;
  CHECK_FALSE(is_super80_quickload(empty));
  CHECK_THROWS_AS(read_super80_quickload(empty), std::runtime_error);

  std::vector<std::uint8_t> bad_signature = {0xFE, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01};
  CHECK_FALSE(is_super80_quickload(bad_signature));
  CHECK_THROWS_AS(read_super80_quickload(bad_signature), std::runtime_error);

  std::vector<std::uint8_t> no_name_end = {0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'X'};
  CHECK_THROWS_AS(read_super80_quickload(no_name_end), std::runtime_error);

  std::vector<std::uint8_t> cut_header = {0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'X', 0x1A, 0x00};
  CHECK_THROWS_AS(read_super80_quickload(cut_header), std::runtime_error);

  std::vector<std::uint8_t> past_end = {0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'X',
                                        0x1A, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x10};
  CHECK_THROWS_AS(read_super80_quickload(past_end), std::runtime_error);
}

} // namespace vitrine::devices
