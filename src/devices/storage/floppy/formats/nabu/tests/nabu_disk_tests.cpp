// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/nabu/nabu_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine;

TEST_CASE("NABU disks: an image becomes tracks and an image again", "[nabudisk]") {
  struct Size {
    std::size_t bytes;
    int cylinders, sides;
  };
  for (const Size size : {Size{204'800, 40, 1}, Size{409'600, 40, 2}, Size{819'200, 80, 2}}) {
    std::vector<std::uint8_t> image(size.bytes);
    for (std::size_t index = 0; index < image.size(); ++index) {
      image[index] = static_cast<std::uint8_t>(index * 7 + index / 1024);
    }
    const devices::FluxDisk disk = devices::flux_from_nabu(image);
    CHECK(disk.cylinders() == size.cylinders);
    CHECK(disk.sides() == size.sides);
    devices::WeakBitRng rng;
    const auto sectors = devices::mfm_format::decode_sectors(*disk.track(0, 0), rng);
    REQUIRE(sectors.size() == 5);
    CHECK(sectors[4].r == 5);
    CHECK(sectors[4].size_bytes() == 1024);
    CHECK((devices::nabu_from_flux(disk) == image));
  }
}

TEST_CASE("NABU disks: other sizes are refused", "[nabudisk]") {
  const std::vector<std::uint8_t> image(163'840);
  CHECK_FALSE(devices::is_nabu_disk_size(image.size()));
  CHECK_THROWS_AS(devices::flux_from_nabu(image), devices::DiskFormatError);
}
