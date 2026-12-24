// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/laser_nic/laser_nic.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

using namespace vitrine;
using devices::NibbleDisk;

namespace {

// Sixteen sectors a track of 512 bytes, each a gap, the two marks and data that differs from sector to sector.
std::vector<std::uint8_t> image_of(std::size_t tracks) {
  std::vector<std::uint8_t> image;
  for (std::size_t track = 0; track < tracks; ++track) {
    for (std::size_t sector = 0; sector < 16; ++sector) {
      const std::size_t start = image.size();
      image.insert(image.end(), 8, 0xFF);
      image.insert(image.end(), {0xD5, 0xAA, 0x96, static_cast<std::uint8_t>(0xAA | track),
                                 static_cast<std::uint8_t>(0xAA | sector), 0xDE, 0xAA});
      image.insert(image.end(), 7, 0xFF);
      image.insert(image.end(), {0xD5, 0xAA, 0xAD});
      for (std::size_t index = 0; index < 343; ++index) {
        image.push_back(static_cast<std::uint8_t>(0x96 + (index + sector) % 32));
      }
      image.insert(image.end(), {0xDE, 0xAA});
      image.resize(start + 512, 0xFF);
    }
  }
  return image;
}

std::vector<std::uint8_t> without_gaps(std::vector<std::uint8_t> bytes) {
  std::erase_if(bytes, [](std::uint8_t value) { return value == 0xFF || value == 0; });
  return bytes;
}

} // namespace

TEST_CASE("Laser .nic: an image becomes cells and comes back with every sector", "[floppy][laser500]") {
  const auto image = image_of(40);
  const auto disk = NibbleDisk::from_nic(image);
  CHECK(disk.sides() == 1);
  CHECK(disk.track_at(45, 0) == 39);
  const auto back = disk.to_nic();
  REQUIRE(back.size() == image.size());
  CHECK(without_gaps(back) == without_gaps(image));
  CHECK(NibbleDisk::from_nic(back).to_nic() == back);
}

TEST_CASE("Laser .nic: two sides follow each other", "[floppy][laser500]") {
  const auto disk = NibbleDisk::from_nic(image_of(80));
  CHECK(disk.sides() == 2);
  CHECK(disk.track_at(3, 0) == 3);
  CHECK(disk.track_at(3, 1) == 43);
}

TEST_CASE("Laser .nic: other files are refused", "[floppy][laser500]") {
  CHECK_FALSE(devices::is_laser_nic({}));
  CHECK_FALSE(devices::is_laser_nic(std::vector<std::uint8_t>(40 * NibbleDisk::kImageTrack, 0xE5)));
  CHECK_THROWS_AS(NibbleDisk::from_nic(image_of(39)), std::runtime_error);
}
