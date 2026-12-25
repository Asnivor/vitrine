// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d80/d80.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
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
