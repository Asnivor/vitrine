// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Nascom CAS full and short blocks", "[nascom_cas]") {
  std::vector<std::uint8_t> file{'N', 'A'};
  const auto add_block = [&](std::uint16_t address, std::uint8_t number, std::size_t length) {
    file.push_back(0xff);
    file.push_back(0xff);
    file.push_back(0xff);
    file.push_back(0xff);
    const std::uint8_t length_byte = length == 256 ? 0 : static_cast<std::uint8_t>(length);
    const std::array<std::uint8_t, 4> header = {static_cast<std::uint8_t>(address),
                                                static_cast<std::uint8_t>(address >> 8), length_byte, number};
    std::uint8_t header_sum = 0;
    for (const auto byte : header) {
      header_sum = static_cast<std::uint8_t>(header_sum + byte);
    }
    file.insert(file.end(), header.begin(), header.end());
    file.push_back(header_sum);
    std::uint8_t data_sum = 0;
    for (std::size_t i = 0; i < length; ++i) {
      const auto byte = static_cast<std::uint8_t>(i * 13 + number);
      file.push_back(byte);
      data_sum = static_cast<std::uint8_t>(data_sum + byte);
    }
    file.push_back(data_sum);
  };
  add_block(0x1000, 2, 256);
  file.push_back(0);
  file.push_back(0);
  add_block(0x1100, 1, 3);

  const auto blocks = read_nascom_cas(file);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].address == 0x1000);
  CHECK(blocks[0].number == 2);
  CHECK(blocks[0].length_byte == 0);
  CHECK(blocks[0].data.size() == 256);
  CHECK(blocks[0].data.front() == 2);
  CHECK(blocks[0].data.back() == static_cast<std::uint8_t>(255 * 13 + 2));
  CHECK(blocks[1].address == 0x1100);
  CHECK(blocks[1].number == 1);
  CHECK(blocks[1].length_byte == 3);
  CHECK(blocks[1].data == std::vector<std::uint8_t>({1, 14, 27}));
}

TEST_CASE("Nascom CAS damage and invalid records", "[nascom_cas]") {
  CHECK_THROWS_AS(read_nascom_cas({}), TapeFormatError);
  CHECK_THROWS_AS(read_nascom_cas(std::vector<std::uint8_t>(20, 0)), TapeFormatError);

  std::vector<std::uint8_t> file = {0xff, 0xff, 0xff, 0xff, 0x00, 0x10, 3, 1, 0x14, 0x11, 0x22, 0x33, 0x66};
  CHECK(read_nascom_cas(file).size() == 1);
  ++file[8];
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
  file.resize(8);
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
}

} // namespace vitrine::devices
