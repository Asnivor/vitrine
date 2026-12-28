// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/mtx_run/mtx_run.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("MTX RUN: base address and payload", "[mtx_run]") {
  const std::vector<std::uint8_t> file{0x00, 0x40, // base &4000
                                       0x04, 0x00, // length 4
                                       0x3E, 0x5A, 0x32, 0x00};
  const auto program = read_mtx_run(file);
  CHECK(program.base == 0x4000);
  REQUIRE(program.data.size() == 4);
  CHECK(std::ranges::equal(program.data, std::span(file).subspan(4)));
}

TEST_CASE("MTX RUN: malformed headers and cut payloads are refused", "[mtx_run]") {
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0x00, 0x40, 0x01}), std::runtime_error);

  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0x00, 0x20, 0x01, 0x00, 0x00}), // base &2000
                  std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0x00, 0x40, 0x05, 0x00, 0x01}), // length past end
                  std::runtime_error);

  const std::vector<std::uint8_t> wraps{0x00, 0xFF, // base &FF00
                                        0x02, 0x01, // length &0102 extends past &10000
                                        0x00, 0x00};
  CHECK_THROWS_AS(read_mtx_run(wraps), std::runtime_error);
}

TEST_CASE("MTX RUN: every prefix through header and payload is bounded", "[mtx_run][damage]") {
  const std::vector<std::uint8_t> whole{
      0x00, 0x40, 0x04, 0x00, 0x3E, 0x5A, 0x32, 0x00,
  };
  for (std::size_t length = 0; length <= whole.size(); ++length) {
    std::vector<std::uint8_t> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto program = read_mtx_run(cut);
      CHECK(program.base >= 0x4000);
      CHECK(program.base <= 0xFFFF);
      CHECK(program.data.size() <= cut.size());
    } catch (const std::runtime_error&) {
    }
  }
}

TEST_CASE("MTX RUN: minimum and maximum base and length values are refused or usable", "[mtx_run][damage]") {
  const std::vector<std::uint8_t> zero_base{0x00, 0x00, 0x00, 0x00};
  CHECK_THROWS_AS(read_mtx_run(zero_base), std::runtime_error);

  const std::vector<std::uint8_t> zero_length{0x00, 0x40, 0x00, 0x00};
  const auto zero = read_mtx_run(zero_length);
  CHECK(zero.base == 0x4000);
  CHECK(zero.data.empty());

  const std::vector<std::uint8_t> largest_base{0xFF, 0xFF, 0x00, 0x00};
  const auto largest = read_mtx_run(largest_base);
  CHECK(largest.base == 0xFFFF);
  CHECK(largest.data.empty());

  const std::vector<std::uint8_t> largest_length{0x00, 0x40, 0xFF, 0xFF};
  CHECK_THROWS_AS(read_mtx_run(largest_length), std::runtime_error);
}

TEST_CASE("MTX RUN: an out of range base is refused", "[mtx_run][damage]") {
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0xFF, 0x3F, 0x00, 0x00}), std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0x00, 0x00, 0x01, 0x00, 0xAA}), std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{0xFF, 0xFF, 0x02, 0x00, 0xAA, 0xBB}), std::runtime_error);
}

TEST_CASE("MTX RUN: empty and uniform files are refused", "[mtx_run][damage]") {
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>(300, 0x00)), std::runtime_error);
  CHECK_THROWS_AS(read_mtx_run(std::vector<std::uint8_t>(300, 0xFF)), std::runtime_error);
}

} // namespace vitrine::devices
