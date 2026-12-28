// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/sorcerer/sorcerer_snapshot.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

namespace {

void write_word(std::vector<std::uint8_t>& image, std::size_t at, std::uint16_t value) {
  image[at] = static_cast<std::uint8_t>(value);
  image[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

} // namespace

TEST_CASE("Sorcerer SNP registers and 64K memory", "[sorcerer]") {
  std::vector<std::uint8_t> image(28 + 0x10000);
  image[0] = 0xF1;
  write_word(image, 1, 0x1020);
  write_word(image, 3, 0x3040);
  write_word(image, 5, 0x5060);
  write_word(image, 7, 0x7080);
  write_word(image, 9, 0x1234);
  write_word(image, 11, 0x5678);
  write_word(image, 13, 0x9ABC);
  write_word(image, 15, 0x4567);
  write_word(image, 17, 0x0123);
  image[19] = 0x06; // IFF1 and IFF2
  image[20] = 0xA5;
  write_word(image, 21, 0xDEF0);
  write_word(image, 23, 0xCDEF);
  image[25] = 2;
  write_word(image, 26, 0x89AB);
  image[28] = 0x11;
  image.back() = 0x99;

  CHECK(is_sorcerer_snapshot(image));
  const SorcererSnapshot snapshot = read_sorcerer_snapshot(image);
  CHECK(snapshot.registers.i == 0xF1);
  CHECK(snapshot.registers.hl2 == 0x1020);
  CHECK(snapshot.registers.de2 == 0x3040);
  CHECK(snapshot.registers.bc2 == 0x5060);
  CHECK(snapshot.registers.af2 == 0x7080);
  CHECK(snapshot.registers.hl == 0x1234);
  CHECK(snapshot.registers.ix == 0x0123);
  CHECK(snapshot.registers.iy == 0x4567);
  CHECK(snapshot.registers.iff1);
  CHECK(snapshot.registers.iff2);
  CHECK(snapshot.registers.r == 0xA5);
  CHECK(snapshot.registers.af == 0xDEF0);
  CHECK(snapshot.registers.sp == 0xCDEF);
  CHECK(snapshot.registers.im == 2);
  CHECK(snapshot.registers.pc == 0x89AB);
  REQUIRE(snapshot.memory.size() == 0x10000);
  CHECK(snapshot.memory.front() == 0x11);
  CHECK(snapshot.memory.back() == 0x99);
}

TEST_CASE("Sorcerer SNP damaged files are refused", "[sorcerer]") {
  CHECK_FALSE(is_sorcerer_snapshot(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_sorcerer_snapshot(std::vector<std::uint8_t>(28 + 0xFFFF)));
  CHECK_THROWS_AS(read_sorcerer_snapshot(std::vector<std::uint8_t>(28 + 0xFFFF)), std::runtime_error);
}

TEST_CASE("Sorcerer SNP cuts after every one of its first bytes", "[sorcerer][damage]") {
  std::vector<std::uint8_t> image(28 + 0x10000, 0);

  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      (void)read_sorcerer_snapshot(std::span<const std::uint8_t>(image.data(), length));
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("Sorcerer SNP prefix " << length << " threw an exception other than std::runtime_error");
    }
  }
}

TEST_CASE("Sorcerer SNP cuts in memory at the end", "[sorcerer][damage]") {
  std::vector<std::uint8_t> image(28 + 0x10000, 0);
  for (std::size_t length = image.size() - 300; length < image.size(); ++length) {
    CHECK_FALSE(is_sorcerer_snapshot(std::span<const std::uint8_t>(image.data(), length)));
    CHECK_THROWS_AS(read_sorcerer_snapshot(std::span<const std::uint8_t>(image.data(), length)), std::runtime_error);
  }
  CHECK(is_sorcerer_snapshot(image));
}

TEST_CASE("Sorcerer SNP empty and uniform bytes remain safe", "[sorcerer][damage]") {
  CHECK_FALSE(is_sorcerer_snapshot(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(read_sorcerer_snapshot(std::vector<std::uint8_t>{}), std::runtime_error);

  std::vector<std::uint8_t> zeroes(28 + 0x10000, 0);
  REQUIRE(is_sorcerer_snapshot(zeroes));
  const SorcererSnapshot zero_snapshot = read_sorcerer_snapshot(zeroes);
  CHECK(zero_snapshot.registers.pc == 0);
  CHECK(zero_snapshot.registers.sp == 0);
  CHECK(zero_snapshot.registers.im == 0);
  CHECK(zero_snapshot.memory.size() == 0x10000);

  std::vector<std::uint8_t> ones(28 + 0x10000, 0xFF);
  REQUIRE(is_sorcerer_snapshot(ones));
  const SorcererSnapshot one_snapshot = read_sorcerer_snapshot(ones);
  CHECK(one_snapshot.registers.pc == 0xFFFF);
  CHECK(one_snapshot.registers.sp == 0xFFFF);
  CHECK(one_snapshot.registers.im == 0);
  CHECK(one_snapshot.memory.front() == 0xFF);
  CHECK(one_snapshot.memory.back() == 0xFF);
}

} // namespace vitrine::devices
