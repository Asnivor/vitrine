// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d80/d80.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <vector>

using namespace vitrine;

TEST_CASE("D80: a disk of one side or two comes back from its bits as it was", "[devices][disk]") {
  for (const std::size_t size : {std::size_t{533'248}, std::size_t{1'066'496}}) {
    CAPTURE(size);
    std::vector<std::uint8_t> image;
    image.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
      image.push_back(static_cast<std::uint8_t>(i * 37 + i / 251));
    }
    CHECK(devices::is_d80(image) == (size == 533'248));
    CHECK(devices::is_d82(image) == (size == 1'066'496));
    CHECK((devices::to_d80(devices::load_d80(image)) == image)); // not expanded: too long for the report
  }
}

TEST_CASE("D80: the tracks have 29 sectors at the edge and 23 at the middle", "[devices][disk]") {
  int sectors = 0;
  for (int track = 1; track <= devices::kD80Tracks; ++track) {
    sectors += devices::d80_sectors(track);
  }
  CHECK(sectors == 533'248 / 256);
  CHECK(devices::d80_sectors(1) == 29);
  CHECK(devices::d80_sectors(39) == 29);
  CHECK(devices::d80_sectors(40) == 27);
  CHECK(devices::d80_sectors(77) == 23);
}

TEST_CASE("D80 every short prefix is refused or rebuilds a bounded disk", "[devices][disk][damage]") {
  std::vector<std::uint8_t> image(533'248);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i * 37 + i / 251);
  }
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span(image).first(length);
    if (devices::is_d80(cut) || devices::is_d82(cut)) {
      CHECK_NOTHROW(devices::load_d80(cut));
    } else {
      CHECK_THROWS_AS(devices::load_d80(cut), devices::GcrFormatError);
    }
  }

  CHECK_THROWS_AS(devices::load_d80(std::vector<std::uint8_t>{}), devices::GcrFormatError);
  CHECK_THROWS_AS(devices::load_d80(std::vector<std::uint8_t>(500'000, 0)), devices::GcrFormatError);
}

TEST_CASE("D80 one side filled with zero or FF stays a bounded exact-size disk", "[devices][disk][damage]") {
  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(533'248, fill);
    CHECK(devices::is_d80(image));
    CHECK_FALSE(devices::is_d82(image));
    CHECK_NOTHROW(devices::load_d80(image));
  }
}

TEST_CASE("D80 track numbers at zero and at their limits", "[devices][disk][damage]") {
  CHECK(devices::d80_sectors(0) == 29);
  CHECK(devices::d80_sectors(-1) == 29);
  CHECK(devices::d80_sectors(std::numeric_limits<int>::max()) == 23);
  CHECK(devices::d80_sectors(std::numeric_limits<int>::min()) == 29);
}

TEST_CASE("D80 a cut and an oversized double-sided image do not add sectors", "[devices][disk][damage]") {
  std::vector<std::uint8_t> one_side(533'247);
  CHECK_FALSE(devices::is_d80(one_side));
  CHECK_THROWS_AS(devices::load_d80(one_side), devices::GcrFormatError);

  std::vector<std::uint8_t> too_large(533'248 + 1);
  CHECK_FALSE(devices::is_d80(too_large));
  CHECK_FALSE(devices::is_d82(too_large));
  CHECK_THROWS_AS(devices::load_d80(too_large), devices::GcrFormatError);
}
