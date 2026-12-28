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

TEST_CASE("Primo PP file cuts after every prefix", "[primo][damage]") {
  std::vector<std::uint8_t> image(300);
  write_word(image, 0, 0x4000);
  write_word(image, 2, 0x4000);
  for (std::size_t at = 4; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at);
  }

  for (std::size_t length = 0; length < image.size(); ++length) {
    try {
      const PrimoProgram program = read_primo_program(std::span<const std::uint8_t>(image.data(), length));
      CHECK(program.load == 0x4000);
      CHECK(program.start == 0x4000);
      CHECK_FALSE(program.snapshot);
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("Primo PP prefix " << length << " threw an exception other than std::runtime_error");
    }
  }
}

TEST_CASE("Primo PSS cuts in its header and memory", "[primo][damage]") {
  std::vector<std::uint8_t> image(38 + 0xC000, 0);
  image[0] = 'P';
  image[1] = 'S';
  image[2] = '0';
  image[3] = '1';
  write_word(image, 20, 0x6000);

  for (std::size_t length = 0; length <= 38; ++length) {
    try {
      (void)read_primo_program(std::span<const std::uint8_t>(image.data(), length));
    } catch (const std::runtime_error&) {
    } catch (...) {
      FAIL("Primo PSS header prefix " << length << " threw an exception other than std::runtime_error");
    }
  }
  for (const std::size_t length : {38 + 0xC000 - 1, 38 + 0xC000 - 128, 38 + 0xBFFF}) {
    CHECK_THROWS_AS(read_primo_program(std::span<const std::uint8_t>(image.data(), length)), std::runtime_error);
  }
}

TEST_CASE("Primo PP zero and largest load and start fields", "[primo][damage]") {
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>{0, 0, 0, 0, 0xA5}), std::runtime_error);

  std::vector<std::uint8_t> largest{0xFF, 0xFF, 0xFF, 0xFF, 0xA5};
  const PrimoProgram program = read_primo_program(largest);
  CHECK(program.load == 0xFFFF);
  CHECK(program.start == 0xFFFF);
  CHECK(program.data == std::vector<std::uint8_t>{0xA5});
  CHECK_FALSE(program.snapshot);
}

TEST_CASE("Primo empty and uniform bytes are refused safely", "[primo][damage]") {
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>{}), std::runtime_error);
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>(300, 0)), std::runtime_error);
  CHECK_THROWS_AS(read_primo_program(std::vector<std::uint8_t>(300, 0xFF)), std::runtime_error);
}

} // namespace vitrine::devices
