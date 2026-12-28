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

TEST_CASE("Galaksija snapshots cut in their first bytes are refused", "[galaksija][damage]") {
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> first(8268);
    first.resize(length);
    CHECK_FALSE(is_galaksija_snapshot(first));
    CHECK_THROWS_AS(read_galaksija_snapshot(first), std::runtime_error);
  }
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> second(8244);
    second.resize(length);
    CHECK_FALSE(is_galaksija_snapshot(second));
    CHECK_THROWS_AS(read_galaksija_snapshot(second), std::runtime_error);
  }
}

TEST_CASE("Galaksija snapshots of every zero or FF byte remain usable", "[galaksija][damage]") {
  std::vector<std::uint8_t> first(8268, 0);
  REQUIRE(is_galaksija_snapshot(first));
  const GalaksijaSnapshot zero = read_galaksija_snapshot(first);
  CHECK(zero.registers.af == 0);
  CHECK(zero.registers.pc == 0);
  CHECK(zero.registers.im == 0);
  CHECK_FALSE(zero.registers.iff1);
  REQUIRE(zero.memory.size() == 0x1800);
  CHECK(zero.memory.front() == 0);
  CHECK(zero.memory.back() == 0);

  std::vector<std::uint8_t> second(8244, 0xFF);
  REQUIRE(is_galaksija_snapshot(second));
  const GalaksijaSnapshot hostile = read_galaksija_snapshot(second);
  CHECK(hostile.registers.af == 0xFFFF);
  CHECK(hostile.registers.hl2 == 0xFFFF);
  CHECK(hostile.registers.iff1);
  CHECK(hostile.registers.im == 0);
  CHECK(hostile.registers.i == 0xFF);
  CHECK(hostile.registers.r == 0xFF);
  REQUIRE(hostile.memory.size() == 0x1800);
  CHECK(hostile.memory.front() == 0xFF);
  CHECK(hostile.memory.back() == 0xFF);
}

TEST_CASE("Galaksija snapshot header cuts expose no extra bytes", "[galaksija][damage]") {
  std::vector<std::uint8_t> image(8268);
  for (std::size_t length = 0x30; length <= 0x40; ++length) {
    image.resize(length);
    CHECK_FALSE(is_galaksija_snapshot(image));
  }
  image.assign(8244, 0);
  for (std::size_t length = 0x18; length <= 0x20; ++length) {
    image.resize(length);
    CHECK_FALSE(is_galaksija_snapshot(image));
  }
  CHECK_FALSE(is_galaksija_snapshot(std::vector<std::uint8_t>{}));
}

TEST_CASE("Galaksija snapshot word extremes decode by hand", "[galaksija][damage]") {
  std::vector<std::uint8_t> image(8268);
  for (std::size_t i = 0; i < 12; ++i) {
    write_word(image, i, i % 2 == 0 ? 0 : 0xFFFF, 4);
  }
  image[0x30] = 0;
  image[0x34] = 1;
  image[0x3C] = 3;
  image[0x40] = 0;
  image[0x44] = 0xFF;
  image[0x48] = 0x00;

  const GalaksijaSnapshot snapshot = read_galaksija_snapshot(image);
  CHECK(snapshot.registers.af == 0);
  CHECK(snapshot.registers.bc == 0xFFFF);
  CHECK(snapshot.registers.de == 0);
  CHECK(snapshot.registers.hl2 == 0xFFFF);
  CHECK_FALSE(snapshot.registers.iff1);
  CHECK(snapshot.registers.iff2);
  CHECK(snapshot.registers.im == 0);
  CHECK(snapshot.registers.i == 0);
  CHECK(snapshot.registers.r == 0x7F);
}

} // namespace vitrine::devices
