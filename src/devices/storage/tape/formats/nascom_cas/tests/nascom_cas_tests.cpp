// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <exception>
#include <span>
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

TEST_CASE("Nascom CAS rejects empty and uniform damaged input", "[nascom_cas][damage]") {
  CHECK_THROWS_AS(read_nascom_cas({}), TapeFormatError);
  CHECK_THROWS_AS(read_nascom_cas(std::vector<std::uint8_t>(300, 0x00)), TapeFormatError);
  CHECK_THROWS_AS(read_nascom_cas(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}

TEST_CASE("Nascom CAS tolerates every short cut through its block", "[nascom_cas][damage]") {
  std::vector<std::uint8_t> file = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x10, 0, 2, 0x11};
  std::uint8_t data_sum = 0;
  for (std::size_t index = 0; index < 256; ++index) {
    const auto value = static_cast<std::uint8_t>(index);
    file.push_back(value);
    data_sum = static_cast<std::uint8_t>(data_sum + value);
  }
  file.push_back(data_sum);

  for (std::size_t length = 0; length < 300; ++length) {
    try {
      const auto blocks = read_nascom_cas(std::span<const std::uint8_t>(file).first(length));
      CHECK_FALSE(blocks.empty());
    } catch (const TapeFormatError&) {
    } catch (const std::exception&) {
      FAIL_CHECK("Nascom CAS cut data threw an exception outside TapeFormatError");
    } catch (...) {
      FAIL_CHECK("Nascom CAS cut data threw a non-standard exception");
    }
  }
}

TEST_CASE("Nascom CAS refuses damaged header and data checksums", "[nascom_cas][damage]") {
  std::vector<std::uint8_t> file = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);

  file = {0xFF, 0xFF, 0xFF, 0xFF, 0x34, 0x12, 3, 1, 0xFF, 0x11, 0x22, 0x33, 0x66};
  ++file[8];
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
  file[8] = 0x44;
  ++file[12];
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
}

TEST_CASE("Nascom CAS length and address boundary values stay usable or are refused", "[nascom_cas][damage]") {
  std::vector<std::uint8_t> file = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0xFF, 0};
  std::uint8_t data_sum = 0;
  for (std::size_t index = 0; index < 256; ++index) {
    const auto value = static_cast<std::uint8_t>(index ^ 0xA5);
    file.push_back(value);
    data_sum = static_cast<std::uint8_t>(data_sum + value);
  }
  std::uint8_t header_sum = 0;
  for (std::size_t index = 4; index < 8; ++index) {
    header_sum = static_cast<std::uint8_t>(header_sum + file[index]);
  }
  file[8] = header_sum;
  file.push_back(data_sum);
  CHECK(read_nascom_cas(file).size() == 1);

  file = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0};
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
  file[6] = 0xFF;
  CHECK_THROWS_AS(read_nascom_cas(file), TapeFormatError);
}

TEST_CASE("A Nascom BASIC program in a .tap becomes what CSAVE writes", "[nascom_cas]") {
  // 10 PRINT and 20 END, with the zero before them and the link of 0 after
  std::vector<std::uint8_t> tap{0, 0, 0xFF, 0, 0x00, 0x11, 10, 0, 0x9E, 0, 0x06, 0x11, 20, 0, 0x80, 0, 0, 0, 0};
  tap[0] = static_cast<std::uint8_t>(tap.size() - 2);
  REQUIRE(is_nascom_basic_tap(tap));
  const auto cas = nascom_cas_from_basic_tap(tap);
  const auto blocks = read_nascom_cas(cas);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].address == 0x10D6);
  CHECK(blocks[0].number == 0);
  const auto& data = blocks[0].data;
  REQUIRE(data.size() == 0x24 + 14);
  CHECK((data[0] == 0x08 && data[1] == 0x11 && data[4] == 0x08)); // the end, three times
  CHECK((data[6] == 0xF9 && data[7] == 0x10));                    // DATA
  CHECK(data[0x24] == 0x00);
  CHECK(data[0x25] == 0x11);

  tap[4] = 0x01; // a link into the middle of a line
  CHECK_FALSE(is_nascom_basic_tap(tap));
  CHECK_THROWS_AS(nascom_cas_from_basic_tap(tap), TapeFormatError);
  const std::vector<std::uint8_t> spectrum{0x13, 0, 0, 0, 'L', 'o', 'a', 'd', 'e', 'r'};
  CHECK_FALSE(is_nascom_basic_tap(spectrum));
}

} // namespace vitrine::devices
