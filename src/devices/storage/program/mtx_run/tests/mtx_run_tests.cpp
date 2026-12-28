// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/mtx_run/mtx_run.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

} // namespace vitrine::devices
