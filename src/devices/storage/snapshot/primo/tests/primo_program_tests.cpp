// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/primo/primo_program.h"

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

TEST_CASE("Primo PP program", "[primo]") {
  std::vector<std::uint8_t> image{0, 0x50, 0, 0x60, 0x11, 0x22, 0x99};
  const PrimoProgram program = read_primo_program(image);
  CHECK(program.load == 0x5000);
  CHECK(program.start == 0x6000);
  CHECK_FALSE(program.snapshot);
  CHECK(program.data == std::vector<std::uint8_t>{0x11, 0x22, 0x99});
}

TEST_CASE("Primo PSS snapshot register state and memory", "[primo]") {
  std::vector<std::uint8_t> image(38 + 0xC000, 0);
  image[0] = 'P';
  image[1] = 'S';
  image[2] = '0';
  image[3] = '1';
  for (std::size_t pair = 0; pair < 4; ++pair) {
    write_word(image, 4 + pair * 2, static_cast<std::uint16_t>(0x1001 + pair));
    write_word(image, 12 + pair * 2, static_cast<std::uint16_t>(0x2001 + pair));
  }
  write_word(image, 20, 0x6000);
  write_word(image, 22, 0x5F00);
  image[24] = 0xF1;
  image[25] = 0xA5;
  write_word(image, 26, 0x4123);
  write_word(image, 28, 0x4567);
  image[30] = 0xE3;
  image[38] = 0x11;
  image[38 + 0xC000 - 1] = 0x99;

  const PrimoProgram snapshot = read_primo_program(image);
  REQUIRE(snapshot.snapshot);
  CHECK(snapshot.load == 0x4000);
  CHECK(snapshot.start == 0x6000);
  CHECK(snapshot.snapshot->main[0] == 0x1001);
  CHECK(snapshot.snapshot->main[3] == 0x1004);
  CHECK(snapshot.snapshot->shadow[0] == 0x2001);
  CHECK(snapshot.snapshot->sp == 0x5F00);
  CHECK(snapshot.snapshot->i == 0xF1);
  CHECK(snapshot.snapshot->r == 0xA5);
  CHECK(snapshot.snapshot->ix == 0x4123);
  CHECK(snapshot.snapshot->iy == 0x4567);
  CHECK(snapshot.snapshot->port == 0xE3);
  CHECK(snapshot.data.front() == 0x11);
  CHECK(snapshot.data.back() == 0x99);
}

TEST_CASE("Primo damaged files are refused", "[primo]") {
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>(38, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>{'P', 'S', '0', '1', 1, 2}), std::runtime_error);
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>{0, 0, 0, 0, 1}), std::runtime_error);
  std::vector<std::uint8_t> overflow{0xFF, 0xFF, 0x00, 0x00, 1, 2};
  CHECK_THROWS_AS(read_primo_program(overflow), std::runtime_error);
}

} // namespace vitrine::devices
