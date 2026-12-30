// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/cbm_crt/cbm_crt.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

void put32(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  data[at] = static_cast<std::uint8_t>(value >> 24);
  data[at + 1] = static_cast<std::uint8_t>(value >> 16);
  data[at + 2] = static_cast<std::uint8_t>(value >> 8);
  data[at + 3] = static_cast<std::uint8_t>(value);
}

void put16(std::vector<std::uint8_t>& data, std::size_t at, std::uint16_t value) {
  data[at] = static_cast<std::uint8_t>(value >> 8);
  data[at + 1] = static_cast<std::uint8_t>(value);
}

std::vector<std::uint8_t> c64_crt() {
  std::vector<std::uint8_t> image(64 + 16 + 4);
  std::memcpy(image.data(), "C64 CARTRIDGE   ", 16);
  put32(image, 16, 64);
  put16(image, 22, 8);
  image[24] = 0;
  image[25] = 0;
  std::memcpy(image.data() + 32, "TEST CART", 9);
  std::memcpy(image.data() + 64, "CHIP", 4);
  put32(image, 68, 20);
  put16(image, 72, 0);
  put16(image, 74, 3);
  put16(image, 76, 0x8000);
  put16(image, 78, 4);
  image[80] = 0x12;
  image[81] = 0x34;
  image[82] = 0x56;
  image[83] = 0x78;
  return image;
}

} // namespace

TEST_CASE("[cbm_crt] A CHIP packet exposes the hardware and ROM bytes", "[cbm_crt]") {
  const std::vector<std::uint8_t> image = c64_crt();
  REQUIRE(is_crt(image));
  REQUIRE(is_crt(image, "C64"));
  CHECK_FALSE(is_crt(image, "VIC20"));

  const CrtFile file = read_crt(image);
  CHECK(file.machine == "C64");
  CHECK(file.type == 8);
  CHECK(file.exrom);
  CHECK(file.game);
  CHECK(file.header == 64);
  CHECK(file.name == "TEST CART");
  REQUIRE(file.chips.size() == 1);
  CHECK(file.chips[0].type == 0);
  CHECK(file.chips[0].bank == 3);
  CHECK(file.chips[0].address == 0x8000);
  CHECK(file.chips[0].data.size() == 4);
  CHECK(file.chips[0].data[0] == 0x12);
  CHECK(file.chips[0].data.back() == 0x78);
  CHECK(crt_type_name("C64", 8) == "Super Games");
  CHECK(crt_type_name("C64", 999).empty());
  CHECK(crt_type_name("VIC20", 1) == "Mega-Cart");
}

TEST_CASE("[cbm_crt] machine signatures and an extended header are recognised", "[cbm_crt]") {
  std::array<const char*, 5> marks = {"C64 CARTRIDGE   ", "C128 CARTRIDGE  ", "CBM2 CARTRIDGE  ", "VIC20 CARTRIDGE ",
                                      "C264 CARTRIDGE  "};
  for (const char* mark : marks) {
    std::vector<std::uint8_t> image(64);
    std::memcpy(image.data(), mark, 16);
    CHECK(is_crt(image));
  }

  std::vector<std::uint8_t> image = c64_crt();
  put32(image, 16, 80);
  image.insert(image.begin() + 64, 16, 0);
  const CrtFile file = read_crt(image);
  CHECK(file.header == 80);
  CHECK(file.chips.size() == 1);
}

TEST_CASE("[cbm_crt] damaged CRT images are refused or marked cut short", "[cbm_crt]") {
  CHECK_FALSE(is_crt({}));
  CHECK_FALSE(is_crt(std::vector<std::uint8_t>(63, 0)));
  CHECK_THROWS_AS(read_crt(std::vector<std::uint8_t>(63, 0)), std::runtime_error);
  std::vector<std::uint8_t> wrong(64);
  std::memcpy(wrong.data(), "BAD! CARTRIDGE  ", 16);
  CHECK_FALSE(is_crt(wrong));

  std::vector<std::uint8_t> cut = c64_crt();
  put16(cut, 78, 8);
  cut.resize(82);
  const CrtFile file = read_crt(cut);
  CHECK(file.chips.empty());
  CHECK(file.cut_short);
}

TEST_CASE("[cbm_crt] CRT prefixes at every length remain bounded", "[cbm_crt][damage]") {
  const std::vector<std::uint8_t> valid = c64_crt();
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> cut(valid.begin(),
                                  valid.begin() + static_cast<std::ptrdiff_t>(std::min(length, valid.size())));
    if (length < 64) {
      CHECK_FALSE(is_crt(cut));
      CHECK_THROWS_AS(read_crt(cut), std::runtime_error);
    } else {
      REQUIRE(is_crt(cut));
      const CrtFile file = read_crt(cut);
      CHECK(file.machine == "C64");
      CHECK(file.header == 64);
      if (length >= valid.size()) {
        REQUIRE(file.chips.size() == 1);
        CHECK(file.chips[0].data.size() == 4);
        CHECK_FALSE(file.cut_short);
      } else {
        CHECK(file.chips.empty());
      }
    }
  }
}

TEST_CASE("[cbm_crt] CRT fixed bytes and an empty file are harmlessly refused", "[cbm_crt][damage]") {
  CHECK_FALSE(is_crt(std::vector<std::uint8_t>(64, 0)));
  CHECK_FALSE(is_crt(std::vector<std::uint8_t>(64, 0xFF)));
  CHECK_FALSE(is_crt({}));
  CHECK_THROWS_AS(read_crt(std::vector<std::uint8_t>(64, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_crt(std::vector<std::uint8_t>(64, 0xFF)), std::runtime_error);
  CHECK_THROWS_AS(read_crt({}), std::runtime_error);

  std::vector<std::uint8_t> image = c64_crt();
  std::fill(image.begin(), image.end(), 0);
  CHECK_FALSE(is_crt(image));
  std::fill(image.begin(), image.end(), 0xFF);
  CHECK_FALSE(is_crt(image));
}

} // namespace vitrine::devices
