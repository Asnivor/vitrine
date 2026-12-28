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

TEST_CASE("NABU disks: every first part of a large image is refused", "[nabudisk][damage]") {
  std::vector<std::uint8_t> image(819'200);
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span(image).first(length);
    CHECK_FALSE(devices::is_nabu_disk_size(cut.size()));
    CHECK_THROWS_AS(devices::flux_from_nabu(cut), devices::DiskFormatError);
  }
}

TEST_CASE("NABU disks: cuts in tracks and sector fields are refused", "[nabudisk][damage]") {
  const std::vector<std::size_t> cuts = {
      256, 512, 1024, devices::kNabuTrackSize - 1, devices::kNabuTrackSize, devices::kNabuTrackSize + 1024};
  for (const std::size_t length : cuts) {
    const std::vector<std::uint8_t> image(length, 0);
    CHECK_FALSE(devices::is_nabu_disk_size(image.size()));
    CHECK_THROWS_AS(devices::flux_from_nabu(image), devices::DiskFormatError);
  }
}

TEST_CASE("NABU disks: zero and FF byte images stay usable at valid lengths", "[nabudisk][damage]") {
  for (const std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(204'800, byte);
    REQUIRE(devices::is_nabu_disk_size(image.size()));
    CHECK_NOTHROW(devices::flux_from_nabu(image));
    const auto disk = devices::flux_from_nabu(image);
    CHECK(disk.cylinders() == 40);
    CHECK(disk.sides() == 1);
  }
  CHECK_FALSE(devices::is_nabu_disk_size(0));
  CHECK_THROWS_AS(devices::flux_from_nabu(std::vector<std::uint8_t>{}), devices::DiskFormatError);
}

TEST_CASE("NABU disks: extreme size values are refused", "[nabudisk][damage]") {
  CHECK_FALSE(devices::is_nabu_disk_size(0));
  CHECK_FALSE(devices::is_nabu_disk_size(1));
  CHECK_FALSE(devices::is_nabu_disk_size(UINT64_MAX));
  CHECK_FALSE(devices::is_nabu_disk_size(0xFFFFFFFFu));
  CHECK_FALSE(devices::is_nabu_disk_size(204'799));
  CHECK_FALSE(devices::is_nabu_disk_size(204'801));
}

TEST_CASE("NABU disks: a sector-sized vector cannot alter the format size", "[nabudisk][damage]") {
  std::vector<std::uint8_t> image(409'600);
  image.assign(409'600, 0);
  REQUIRE(devices::is_nabu_disk_size(image.size()));
  const auto disk = devices::flux_from_nabu(image);
  CHECK(disk.cylinders() == 40);
  CHECK(disk.sides() == 2);
  CHECK(devices::nabu_from_flux(disk).size() == 409'600);
}
