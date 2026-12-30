// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/anadisk/anadisk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

void add_record(std::vector<std::uint8_t>& image, std::uint8_t found_c, std::uint8_t found_h, std::uint8_t c,
                std::uint8_t h, std::uint8_t r, std::uint8_t n, std::vector<std::uint8_t> data) {
  image.push_back(found_c);
  image.push_back(found_h);
  image.push_back(c);
  image.push_back(h);
  image.push_back(r);
  image.push_back(n);
  image.push_back(static_cast<std::uint8_t>(data.size()));
  image.push_back(static_cast<std::uint8_t>(data.size() >> 8));
  image.insert(image.end(), data.begin(), data.end());
}

std::vector<std::uint8_t> anadisk_sample() {
  std::vector<std::uint8_t> image;
  add_record(image, 3, 0, 3, 0, 1, 1, std::vector<std::uint8_t>(256, 0x11));
  add_record(image, 3, 1, 3, 1, 2, 2, std::vector<std::uint8_t>(512, 0x22));
  add_record(image, 3, 1, 3, 1, 3, 2, std::vector<std::uint8_t>(512, 0x33));
  return image;
}

} // namespace

TEST_CASE("AnaDisk records become two MFM tracks", "[anadisk]") {
  const auto image = anadisk_sample();
  REQUIRE(is_anadisk(image));
  CHECK(is_known_disk_image(image));
  const auto disk = load_disk_image(image);
  CHECK(disk.cylinders() == 4);
  CHECK(disk.sides() == 2);

  for (const int side : {0, 1}) {
    const auto track = disk.track(3, side);
    REQUIRE(track != nullptr);
    WeakBitRng rng;
    const auto sectors = mfm_format::decode_sectors(*track, rng);
    REQUIRE_FALSE(sectors.empty());
    if (side == 0) {
      CHECK(sectors[0].r == 1);
      CHECK(sectors[0].n == 1);
      CHECK(sectors[0].data.size() == 256);
      CHECK(sectors[0].data.back() == 0x11);
    } else {
      CHECK(sectors.size() == 2);
      CHECK(sectors[0].r == 2);
      CHECK(sectors[1].r == 3);
      CHECK(sectors[1].data.back() == 0x33);
    }
  }
}

TEST_CASE("AnaDisk rejects malformed records and cut-off data", "[anadisk]") {
  CHECK_FALSE(is_anadisk({}));
  CHECK_FALSE(is_anadisk(std::vector<std::uint8_t>(64, 0)));

  auto cut = anadisk_sample();
  cut.pop_back();
  CHECK_FALSE(is_anadisk(cut));
  CHECK_THROWS_AS(flux_from_anadisk(cut), DiskFormatError);

  auto bad_length = anadisk_sample();
  bad_length[6] = 0xFF;
  bad_length[7] = 0xFF;
  CHECK_FALSE(is_anadisk(bad_length));
  CHECK_THROWS_AS(flux_from_anadisk(bad_length), DiskFormatError);

  auto bad_cylinder = anadisk_sample();
  bad_cylinder[0] = 86; // 86 is beyond the reader's 85-cylinder limit
  CHECK_FALSE(is_anadisk(bad_cylinder));
  CHECK_THROWS_AS(flux_from_anadisk(bad_cylinder), DiskFormatError);

  auto bad_size = anadisk_sample();
  bad_size[5] = 7;
  CHECK_FALSE(is_anadisk(bad_size));
}

} // namespace vitrine::devices
