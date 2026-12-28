// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/atari_car/atari_car.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("[atari_car] A CART image exposes its board, checksum and ROM", "[atari_car]") {
  std::vector<std::uint8_t> image(16 + 8192);
  image[0] = 'C';
  image[1] = 'A';
  image[2] = 'R';
  image[3] = 'T';
  image[4] = 0;
  image[5] = 0;
  image[6] = 0;
  image[7] = 1; // Standard 8K
  image[8] = 0;
  image[9] = 0;
  image[10] = 0;
  image[11] = 0x42;
  image[12] = 0;
  image[13] = 0;
  image[14] = 0;
  image[15] = 0;
  image[16] = 0x12;
  image.back() = 0x34;

  REQUIRE(is_car(image));
  const CarFile file = read_car(image);
  CHECK(file.type == 1);
  CHECK(file.sum == 0x42);
  REQUIRE(file.rom.size() == 8192);
  CHECK(file.rom.front() == 0x12);
  CHECK(file.rom.back() == 0x34);

  const CarType* type = car_type(file.type);
  REQUIRE(type != nullptr);
  CHECK(type->number == 1);
  CHECK(type->kb == 8);
  CHECK(std::string(type->name) == "Standard 8K");
}

TEST_CASE("[atari_car] Every known board number has one type table entry", "[atari_car]") {
  CHECK(car_type(57)->kb == 2); // 2K Standard 2K cart
  CHECK(std::string(car_type(58)->name) == "Standard 4K");
  CHECK(car_type(61)->kb == 2048); // MegaMax 2M
  CHECK(std::string(car_type(76)->name) == "Williams 16K");
  CHECK(car_type(999) == nullptr);
}

TEST_CASE("[atari_car] damaged images are refused safely", "[atari_car]") {
  CHECK_FALSE(is_car({}));
  CHECK_FALSE(is_car(std::vector<std::uint8_t>(15, 0)));
  CHECK_THROWS_AS(read_car(std::vector<std::uint8_t>(15, 0)), std::runtime_error);
  std::array<std::uint8_t, 16> wrong = {'X', 'A', 'R', 'T', 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK_FALSE(is_car(wrong));
  std::array<std::uint8_t, 16> empty_rom = {'C', 'A', 'R', 'T', 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0};
  REQUIRE(is_car(empty_rom));
  const CarFile file = read_car(empty_rom);
  CHECK(file.rom.empty());
  CHECK(car_type(file.type)->kb == 2);
}

TEST_CASE("Atari cartridge damage: every prefix through a few hundred bytes is bounded", "[atari_car][damage]") {
  std::vector<std::uint8_t> image(16 + 32, 0);
  image[0] = 'C';
  image[1] = 'A';
  image[2] = 'R';
  image[3] = 'T';
  image[4] = 0;
  image[5] = 0;
  image[6] = 0;
  image[7] = 57;

  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::span<const std::uint8_t> prefix(image.data(), length);
    if (length < 16) {
      CHECK_FALSE(is_car(prefix));
      CHECK_THROWS_AS(read_car(prefix), std::runtime_error);
    } else {
      REQUIRE(is_car(prefix));
      const CarFile file = read_car(prefix);
      CHECK(file.type == 57);
      CHECK(file.rom.size() == length - 16);
    }
  }
}

TEST_CASE("Atari cartridge damage: damaged headers and cut mid-header bytes are safe", "[atari_car][damage]") {
  std::array<std::uint8_t, 16> wrong_signature = {'X', 'A', 'R', 'T', 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK_FALSE(is_car(wrong_signature));
  CHECK_THROWS_AS(read_car(wrong_signature), std::runtime_error);

  std::array<std::uint8_t, 16> mid_header = {'C', 'A', 'R', 'T', 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0};
  mid_header[8] = 0xFF;
  mid_header[9] = 0xFF;
  mid_header[10] = 0xFF;
  mid_header[11] = 0xFF;
  REQUIRE(is_car(mid_header));
  CHECK(read_car(mid_header).sum == 0xFFFFFFFFu);

  mid_header.fill(0);
  CHECK_FALSE(is_car(mid_header));
  CHECK_THROWS_AS(read_car(mid_header), std::runtime_error);
  mid_header.fill(0xFF);
  CHECK_FALSE(is_car(mid_header));
  CHECK_THROWS_AS(read_car(mid_header), std::runtime_error);
}

TEST_CASE("Atari cartridge damage: zero and maximum numeric fields stay bounded", "[atari_car][damage]") {
  std::array<std::uint8_t, 16> zero = {'C', 'A', 'R', 'T', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  REQUIRE(is_car(zero));
  const CarFile zero_file = read_car(zero);
  CHECK(zero_file.type == 0);
  CHECK(zero_file.sum == 0);
  CHECK(zero_file.rom.empty());

  std::array<std::uint8_t, 16> maximum = {'C',  'A',  'R',  'T',  0x7F, 0xFF, 0xFF, 0xFF,
                                          0xFF, 0xFF, 0xFF, 0xFF, 0,    0,    0,    0};
  REQUIRE(is_car(maximum));
  const CarFile maximum_file = read_car(maximum);
  CHECK(maximum_file.type == 2147483647);
  CHECK(maximum_file.sum == 0xFFFFFFFFu);
  CHECK(maximum_file.rom.empty());
  CHECK(car_type(maximum_file.type) == nullptr);
}

TEST_CASE("Atari cartridge damage: empty and unknown headers throw runtime error", "[atari_car][damage]") {
  CHECK_FALSE(is_car({}));
  CHECK_THROWS_AS(read_car({}), std::runtime_error);

  std::vector<std::uint8_t> image(15, 0xFF);
  CHECK_FALSE(is_car(image));
  CHECK_THROWS_AS(read_car(image), std::runtime_error);

  image.resize(16);
  image[0] = 'C';
  image[1] = 'A';
  image[2] = 'R';
  image[3] = 'T';
  REQUIRE(is_car(image));
  CHECK(car_type(read_car(image).type) == nullptr);
}

} // namespace vitrine::devices
