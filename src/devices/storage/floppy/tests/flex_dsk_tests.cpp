// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine;

std::vector<std::uint8_t> image_of(int cylinders, int sectors) {
  std::vector<std::uint8_t> image(static_cast<std::size_t>(cylinders * sectors * 256));
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index * 3 + index / 256);
  }
  image[0x226] = static_cast<std::uint8_t>(cylinders - 1);
  image[0x227] = static_cast<std::uint8_t>(sectors);
  return image;
}

} // namespace

TEST_CASE("FLEX disk images: every size comes back as it was", "[flexdsk]") {
  struct Size {
    int cylinders;
    int sectors;
  };
  for (const Size size : {Size{77, 15}, Size{77, 30}, Size{35, 10}, Size{40, 20}, Size{40, 18}, Size{40, 36}}) {
    CAPTURE(size.cylinders, size.sectors);
    const auto image = image_of(size.cylinders, size.sectors);
    REQUIRE(devices::is_flex_disk(image));
    const auto disk = devices::flux_from_flex(image);
    CHECK(disk.cylinders() == size.cylinders);
    CHECK(devices::flex_from_flux(disk) == image);
  }
}

TEST_CASE("FLEX disk images: track 0 of a double-density disk is in single density", "[flexdsk]") {
  auto image = image_of(40, 36);
  constexpr std::size_t kSide = 18 * 256;
  constexpr std::size_t kSpare = 10 * 256;
  for (const std::size_t side : {std::size_t{0}, kSide}) {
    std::fill(image.begin() + static_cast<std::ptrdiff_t>(side + kSpare),
              image.begin() + static_cast<std::ptrdiff_t>(side + kSide), std::uint8_t{0});
    image[side + 9 * 256] = 0; // the end of the directory's chain
    image[side + 9 * 256 + 1] = 0;
  }
  const auto disk = devices::flux_from_flex(image);
  devices::WeakBitRng rng;
  CHECK(devices::fm_format::decode_sectors(*disk.track(0, 0), rng).size() == 10);
  const auto second = devices::fm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(second.size() == 10);
  CHECK(second[0].r == 11);
  CHECK(devices::fm_format::decode_sectors(*disk.track(1, 0), rng).empty());
  CHECK(devices::flex_from_flux(disk) == image);
}

TEST_CASE("FLEX disk images: a 6800's boot sector is numbered 0, and comes back in its place", "[flexdsk]") {
  auto image = image_of(35, 10);
  image[0] = 0x8E; // LDS #, and a branch
  image[3] = 0x20;
  const auto disk = devices::flux_from_flex(image);
  devices::WeakBitRng rng;
  const auto sectors = devices::fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 10);
  CHECK(sectors[0].r == 0);
  CHECK(sectors[1].r == 2);
  CHECK(devices::flex_from_flux(disk) == image);
}

TEST_CASE("FLEX disk images: something else is refused", "[flexdsk]") {
  CHECK_FALSE(devices::is_flex_disk(std::vector<std::uint8_t>(295680)));
  CHECK_THROWS_AS(devices::flux_from_flex(std::vector<std::uint8_t>(1000)), devices::DiskFormatError);
}
