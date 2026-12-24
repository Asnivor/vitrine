// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/twiggy/twiggy_image.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeader = 84;
constexpr std::size_t kSectors = 1702;
constexpr std::size_t kSectorBytes = 512;
constexpr std::size_t kTagBytes = 12;

std::vector<std::uint8_t> twiggy_image(bool tags) {
  std::vector<std::uint8_t> image(kHeader + kSectors * (kSectorBytes + (tags ? kTagBytes : 0)));
  std::uint32_t value = 0x12345678;
  for (std::size_t at = kHeader; at < image.size(); ++at) {
    value = value * 1664525u + 1013904223u;
    image[at] = static_cast<std::uint8_t>(value >> 24);
  }
  const auto put = [&](std::size_t at, std::size_t number) {
    for (std::size_t i = 0; i < 4; ++i) {
      image[at + i] = static_cast<std::uint8_t>(number >> (24 - 8 * i));
    }
  };
  put(0x40, kSectors * kSectorBytes);
  put(0x44, tags ? kSectors * kTagBytes : 0);
  image[0x50] = 0x54;
  image[0x51] = 0x01;
  image[0x52] = 1;
  return image;
}

} // namespace

TEST_CASE("Twiggy disk: its zones hold 851 sectors a side", "[twiggy]") {
  int sectors = 0;
  for (int track = 0; track < TwiggyDisk::kDataTracks; ++track) {
    sectors += TwiggyDisk::sectors(track);
  }
  CHECK(sectors == 851);
  CHECK(TwiggyDisk::sectors(0) == 22);
  CHECK(TwiggyDisk::sectors(45) == 15);
  // the two sides' tracks run opposite ways
  CHECK(TwiggyDisk::place_of(0, 0) == 46);
  CHECK(TwiggyDisk::place_of(0, 1) == 1);
  CHECK(TwiggyDisk::track_at(TwiggyDisk::place_of(17, 0), 0) == 17);
  CHECK(TwiggyDisk::track_at(TwiggyDisk::place_of(17, 1), 1) == 17);
}

TEST_CASE("Twiggy disk: an image's sectors and tags survive the GCR", "[twiggy]") {
  const auto image = twiggy_image(true);
  CHECK(is_twiggy_image(image, image.size()));
  const TwiggyImage disk = load_twiggy_image(image);
  CHECK_FALSE(disk.disk.has_writes());
  for (int side = 0; side < TwiggyDisk::kSides; ++side) {
    for (int place = 0; place < TwiggyDisk::kPlaces; ++place) {
      const int track = TwiggyDisk::track_at(place, side);
      CHECK(disk.disk.track(place, side).cell_count == TwiggyDisk::nominal_cells(track));
    }
  }
  const auto written = write_twiggy_image(disk);
  REQUIRE(written.size() == image.size());
  // all but the header's checksums, which the image above left out
  CHECK(std::vector(written.begin() + kHeader, written.end()) == std::vector(image.begin() + kHeader, image.end()));
  CHECK(std::vector(written.begin(), written.begin() + 0x48) == std::vector(image.begin(), image.begin() + 0x48));
}

TEST_CASE("Twiggy disk: an image without tags, or of another disk, is refused", "[twiggy]") {
  CHECK_THROWS_AS(load_twiggy_image(twiggy_image(false)), TwiggyImageError);
  CHECK_THROWS_AS(load_twiggy_image(std::vector<std::uint8_t>(409600)), TwiggyImageError);
}

} // namespace vitrine::devices
