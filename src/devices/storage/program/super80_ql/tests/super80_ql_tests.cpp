// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/super80_ql/super80_ql.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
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

TEST_CASE("Super-80 quickload: every cut prefix is refused or gives memory", "[super80_ql][damage]") {
  const std::vector<std::uint8_t> file{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'H',  'I', 0x1A,
                                       0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x10, 0x20, 0x30};
  for (std::size_t length = 0; length <= 300; ++length) {
    if (length > file.size()) {
      continue;
    }
    INFO(length);
    std::vector<std::uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
    if (length < file.size()) {
      CHECK_THROWS_AS(read_super80_quickload(cut), std::runtime_error);
    } else {
      REQUIRE_NOTHROW(read_super80_quickload(cut));
    }
  }
}

TEST_CASE("Super-80 quickload: zero, FF and empty input is refused", "[super80_ql][damage]") {
  CHECK_FALSE(is_super80_quickload(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_super80_quickload(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_FALSE(is_super80_quickload(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_super80_quickload(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(read_super80_quickload(std::vector<std::uint8_t>(300, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_super80_quickload(std::vector<std::uint8_t>(300, 0xFF)), std::runtime_error);
}

TEST_CASE("Super-80 quickload: no name terminator or cut header is refused", "[super80_ql][damage]") {
  std::vector<std::uint8_t> no_end{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01};
  no_end.insert(no_end.end(), 300, 'X');
  CHECK_THROWS_AS(read_super80_quickload(no_end), std::runtime_error);

  std::vector<std::uint8_t> cut_header{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'X', 0x1A};
  for (std::size_t length = 0; length < 6; ++length) {
    INFO(length);
    cut_header.push_back(0);
    CHECK_THROWS_AS(read_super80_quickload(cut_header), std::runtime_error);
  }
}

TEST_CASE("Super-80 quickload: the last address at zero and 0xFFFF is bounded", "[super80_ql][damage]") {
  std::vector<std::uint8_t> at_zero{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'Z',
                                    0x1A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7F};
  const auto zero = read_super80_quickload(at_zero);
  CHECK(zero.name == "Z");
  REQUIRE(zero.memory.size() == 1);
  CHECK(zero.memory[0] == 0x7F);

  std::vector<std::uint8_t> at_maximum{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'M',
                                       0x1A, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  at_maximum.insert(at_maximum.end(), 65536, 0xA5);
  const auto maximum = read_super80_quickload(at_maximum);
  CHECK(maximum.name == "M");
  REQUIRE(maximum.memory.size() == 65536);
  CHECK(maximum.memory.front() == 0xA5);
  CHECK(maximum.memory.back() == 0xA5);
}

TEST_CASE("Super-80 quickload: a last address past the data throws runtime_error", "[super80_ql][damage]") {
  std::vector<std::uint8_t> past_end{0xFD, 0x00, 0x80, 0x00, 0x00, 0xF9, 0x01, 'X',
                                     0x1A, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x10};
  CHECK_THROWS_AS(read_super80_quickload(past_end), std::runtime_error);
}
} // namespace vitrine::devices
