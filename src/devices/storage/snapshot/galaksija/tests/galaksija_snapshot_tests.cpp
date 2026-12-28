// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/galaksija/galaksija_snapshot.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

namespace {

void write_word(std::vector<std::uint8_t>& image, std::size_t index, std::uint16_t value, std::size_t step) {
  image[index * step] = static_cast<std::uint8_t>(value);
  image[index * step + 1] = static_cast<std::uint8_t>(value >> 8);
}

} // namespace

TEST_CASE("Galaksija 8268-byte snapshot layout", "[galaksija]") {
  std::vector<std::uint8_t> image(8268);
  const std::array<std::uint16_t, 12> values = {0x1234, 0x5678, 0x9ABC, 0xDEF0, 0x0123, 0x4567,
                                                0x89AB, 0xCDEF, 0x1020, 0x3040, 0x5060, 0x7080};
  for (std::size_t i = 0; i < values.size(); ++i) {
    write_word(image, i, values[i], 4);
  }
  image[0x30] = 1;
  image[0x34] = 0;
  image[0x3C] = 2;
  image[0x40] = 0xF1;
  image[0x44] = 0x55;
  image[0x48] = 0x80;
  image[0x084C] = 0x11;
  image[0x084C + 0x1800 - 1] = 0x99;

  CHECK(is_galaksija_snapshot(image));
  const GalaksijaSnapshot snapshot = read_galaksija_snapshot(image);
  CHECK(snapshot.registers.af == 0x1234);
  CHECK(snapshot.registers.bc == 0x5678);
  CHECK(snapshot.registers.de == 0x9ABC);
  CHECK(snapshot.registers.hl == 0xDEF0);
  CHECK(snapshot.registers.ix == 0x0123);
  CHECK(snapshot.registers.iy == 0x4567);
  CHECK(snapshot.registers.pc == 0x89AB);
  CHECK(snapshot.registers.sp == 0xCDEF);
  CHECK(snapshot.registers.af2 == 0x1020);
  CHECK(snapshot.registers.bc2 == 0x3040);
  CHECK(snapshot.registers.de2 == 0x5060);
  CHECK(snapshot.registers.hl2 == 0x7080);
  CHECK(snapshot.registers.iff1);
  CHECK_FALSE(snapshot.registers.iff2);
  CHECK(snapshot.registers.im == 2);
  CHECK(snapshot.registers.i == 0xF1);
  CHECK(snapshot.registers.r == 0xD5); // low 7 bits from 0x55, bit 7 from 0x80
  REQUIRE(snapshot.memory.size() == 0x1800);
  CHECK(snapshot.memory.front() == 0x11);
  CHECK(snapshot.memory.back() == 0x99);
}

TEST_CASE("Galaksija 8244-byte snapshot layout", "[galaksija]") {
  std::vector<std::uint8_t> image(8244);
  const std::array<std::uint16_t, 12> values = {0x1234, 0x5678, 0x9ABC, 0xDEF0, 0x0123, 0x4567,
                                                0x89AB, 0xCDEF, 0x1020, 0x3040, 0x5060, 0x7080};
  for (std::size_t i = 0; i < values.size(); ++i) {
    write_word(image, i, values[i], 2);
  }
  image[0x18] = 0x05; // IFF1, IM 2
  image[0x19] = 0xF2;
  image[0x1A] = 0xA6;
  image[0x0834] = 0x22;
  image[0x0834 + 0x1800 - 1] = 0x88;

  CHECK(is_galaksija_snapshot(image));
  const GalaksijaSnapshot snapshot = read_galaksija_snapshot(image);
  CHECK(snapshot.registers.pc == 0x89AB);
  CHECK(snapshot.registers.sp == 0xCDEF);
  CHECK(snapshot.registers.iff1);
  CHECK(snapshot.registers.im == 2);
  CHECK(snapshot.registers.i == 0xF2);
  CHECK(snapshot.registers.r == 0xA6);
  REQUIRE(snapshot.memory.size() == 0x1800);
  CHECK(snapshot.memory.front() == 0x22);
  CHECK(snapshot.memory.back() == 0x88);
}

TEST_CASE("Galaksija snapshot damaged files are refused", "[galaksija]") {
  CHECK_FALSE(is_galaksija_snapshot(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_galaksija_snapshot(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_FALSE(is_galaksija_snapshot(std::vector<std::uint8_t>(8267)));
  CHECK_FALSE(is_galaksija_snapshot(std::vector<std::uint8_t>(8245)));
  CHECK_THROWS_AS(read_galaksija_snapshot(std::vector<std::uint8_t>(8267)), std::runtime_error);
}

} // namespace vitrine::devices
