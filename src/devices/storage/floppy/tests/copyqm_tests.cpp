// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/copyqm/copyqm.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

// Two cylinders of one side, four sectors of 128 bytes from 0, each second one next on the track. The first track is as
// it is, the second one byte repeated.
std::vector<std::uint8_t> sample() {
  std::vector<std::uint8_t> image(133, 0);
  image[0] = 'C';
  image[1] = 'Q';
  image[2] = 0x14;
  image[0x03] = 128;
  image[0x10] = 4;
  image[0x12] = 1;
  image[0x5A] = image[0x5B] = 2;
  image[0x71] = 0xFF;
  image[0x74] = 2;
  constexpr std::string_view kComment = "a comment";
  image[0x6F] = static_cast<std::uint8_t>(kComment.size());
  image.insert(image.end(), kComment.begin(), kComment.end());
  image.insert(image.end(), {0x00, 0x02}); // 512 bytes follow
  for (int byte = 0; byte < 512; ++byte) {
    image.push_back(static_cast<std::uint8_t>(byte / 128 * 16 + 1));
  }
  image.insert(image.end(), {0x00, 0xFE, 0x77}); // -512: 77 repeated
  return image;
}

std::vector<DecodedSector> decoded(const MfmTrack& track) {
  WeakBitRng random;
  return mfm_format::decode_sectors(track, random);
}

} // namespace

TEST_CASE("CopyQM file becomes a disk", "[floppy][copyqm]") {
  const auto image = sample();
  REQUIRE(is_copyqm(image));
  CHECK(is_known_disk_image(image));
  const auto disk = load_disk_image(image);
  CHECK(disk.cylinders() == 2);
  CHECK(disk.sides() == 1);
  const auto track = disk.track(0, 0);
  REQUIRE(track != nullptr);
  const auto sectors = decoded(*track);
  REQUIRE(sectors.size() == 4);
  constexpr int kOrder[] = {0, 2, 1, 3};
  for (std::size_t n = 0; n < sectors.size(); ++n) {
    CHECK(int{sectors[n].r} == kOrder[n]);
    CHECK(sectors[n].data == std::vector<std::uint8_t>(128, static_cast<std::uint8_t>(kOrder[n] * 16 + 1)));
  }
  const auto second = disk.track(1, 0);
  REQUIRE(second != nullptr);
  CHECK(decoded(*second)[3].data == std::vector<std::uint8_t>(128, 0x77));
}

TEST_CASE("CopyQM file: what isn't one, and one that is cut short", "[floppy][copyqm]") {
  auto image = sample();
  image.resize(400);
  CHECK(is_copyqm(image));
  CHECK_NOTHROW(flux_from_copyqm(image)); // the rest is filled
  image.resize(140);
  CHECK_THROWS_AS(flux_from_copyqm(image), DiskFormatError);
  CHECK_FALSE(is_copyqm({}));
  image = sample();
  image[0x12] = 3;
  CHECK_FALSE(is_copyqm(image));
}
