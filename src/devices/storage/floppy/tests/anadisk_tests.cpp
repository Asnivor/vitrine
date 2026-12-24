// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/anadisk/anadisk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

// Two sides of a cylinder, five sectors of 1024 bytes each, filled with their own number.
std::vector<std::uint8_t> dump() {
  std::vector<std::uint8_t> image;
  for (std::uint8_t side = 0; side < 2; ++side) {
    for (std::uint8_t number = 1; number <= 5; ++number) {
      for (const int byte : {3, int{side}, 3, int{side}, int{number}, 3, 0x00, 0x04}) {
        image.push_back(static_cast<std::uint8_t>(byte));
      }
      image.insert(image.end(), 1024, static_cast<std::uint8_t>(side * 16 + number));
    }
  }
  return image;
}

} // namespace

TEST_CASE("AnaDisk dump becomes a disk", "[floppy][anadisk]") {
  const auto image = dump();
  REQUIRE(is_anadisk(image));
  CHECK(is_known_disk_image(image));
  const FluxDisk disk = load_disk_image(image);
  const auto track = disk.track(3, 1);
  REQUIRE(track != nullptr);
  WeakBitRng random;
  const auto sectors = mfm_format::decode_sectors(*track, random);
  REQUIRE(sectors.size() == 5);
  CHECK(sectors[2].r == 3);
  CHECK(sectors[2].n == 3);
  REQUIRE(sectors[2].data.size() == 1024);
  CHECK(sectors[2].data[1000] == 0x13);
}

TEST_CASE("AnaDisk dump: what doesn't add up isn't one", "[floppy][anadisk]") {
  auto image = dump();
  image.pop_back();
  CHECK_FALSE(is_anadisk(image));
  CHECK_FALSE(is_anadisk(std::vector<std::uint8_t>(819200, 0)));
  CHECK_FALSE(is_anadisk(std::vector<std::uint8_t>(819200, 0xE5)));
  CHECK_FALSE(is_anadisk({}));
}
