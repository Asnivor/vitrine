// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// D81: in-memory 1581 images exercise the 80-track, 40-logical-sector mapping and round trips.

#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kTracks = 80;
constexpr std::size_t kLogicalSectors = 40;
constexpr std::size_t kSize = kTracks * kLogicalSectors * 256;

std::vector<std::uint8_t> patterned_d81() {
  std::vector<std::uint8_t> image(kSize, 0);
  for (std::size_t logical = 0; logical < kSize / 256; ++logical) {
    const std::size_t c = logical / kLogicalSectors;
    const std::size_t r = logical % kLogicalSectors;
    auto& sector = image[logical * 256];
    sector = static_cast<std::uint8_t>(c);
    image[logical * 256 + 1] = static_cast<std::uint8_t>(r);
    image[logical * 256 + 2] = 0xA5;
    image[logical * 256 + 3] = static_cast<std::uint8_t>(logical);
  }
  return image;
}

std::size_t first_logical(int cylinder, int side_byte) {
  return (static_cast<std::size_t>(cylinder) * 2 + static_cast<std::size_t>(side_byte)) * 20;
}

} // namespace

TEST_CASE("D81: every physical sector exposes the correct logical bytes", "[d81]") {
  const auto image = patterned_d81();
  REQUIRE(is_d81(image));

  const auto disk = load_d81(image);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);

  for (int cylinder = 0; cylinder < 80; ++cylinder) {
    for (int head = 0; head < 2; ++head) {
      const int side_byte = head ^ 1;
      const auto track = disk.track(cylinder, head);
      REQUIRE(track);
      WeakBitRng rng;
      const auto sectors = mfm_format::decode_sectors(*track, rng);
      REQUIRE(sectors.size() == 10);
      for (int r = 1; r <= 10; ++r) {
        const auto sector =
            std::find_if(sectors.begin(), sectors.end(), [r](const DecodedSector& candidate) { return candidate.r == r; });
        REQUIRE(sector != sectors.end());
        INFO("cylinder " << cylinder << " head " << head << " sector " << r);
        CHECK(sector->c == cylinder);
        CHECK(sector->h == side_byte);
        CHECK(sector->r == r);
        CHECK(sector->id_crc_ok);
        CHECK(sector->data_crc_ok);
        CHECK(sector->size_bytes() == 512);

        const std::size_t at = (first_logical(cylinder, side_byte) + static_cast<std::size_t>(r - 1) * 2) * 256;
        CHECK(sector->data == std::vector<std::uint8_t>(image.begin() + static_cast<std::ptrdiff_t>(at),
                                                        image.begin() + static_cast<std::ptrdiff_t>(at + 512)));
      }
    }
  }
}

TEST_CASE("D81: error-info is accepted and ignored", "[d81]") {
  auto image = patterned_d81();
  image.resize(kSize + 80 * 40);
  for (std::size_t i = kSize; i < image.size(); ++i) {
    image[i] = 0;
  }
  image[kSize] = 1;

  REQUIRE(is_d81(image));
  const auto disk = load_d81(image);
  const auto track = disk.track(0, 1);
  REQUIRE(track);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE_FALSE(sectors.empty());
  CHECK(sectors.front().data_crc_ok);
  CHECK(sectors.front().data[0] == 0);
  CHECK(sectors.front().data[1] == 0);
}

TEST_CASE("D81: wrong sizes are rejected", "[d81]") {
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kSize - 1)));
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kSize + 1)));
  CHECK_FALSE(is_d81(std::vector<std::uint8_t>(kSize + 80 * 40 + 1)));
}

TEST_CASE("D81: a written sector round-trips through the image", "[d81]") {
  const auto source = patterned_d81();
  auto disk = load_d81(source);

  std::vector<TrackSector> sectors;
  for (int r = 1; r <= 10; ++r) {
    TrackSector sector;
    sector.c = 0;
    sector.h = 0;
    sector.r = static_cast<std::uint8_t>(r);
    sector.n = 2;
    sector.data.resize(512);
    for (std::size_t i = 0; i < sector.data.size(); ++i) {
      sector.data[i] = static_cast<std::uint8_t>(0x40 + r * 5 + i);
    }
    sectors.push_back(std::move(sector));
  }
  disk.write_track(0, 1, mfm_format::build_standard_track(sectors, 35));

  const auto written = to_d81(disk);
  REQUIRE(written.size() == kSize);
  for (int r = 1; r <= 10; ++r) {
    const std::size_t at = (static_cast<std::size_t>(r - 1) * 2) * 256;
    for (std::size_t i = 0; i < 512; ++i) {
      CHECK(written[at + i] == static_cast<std::uint8_t>(0x40 + r * 5 + i));
    }
  }
}

TEST_CASE("D81: a captured 1581 disk goes in as its tracks and comes back as an HFE", "[d81][flux]") {
  const auto image = patterned_d81();
  const auto captured = hfe_from_flux(load_d81(image));
  FluxDisk disk = load_1581_disk(captured, "disk.hfe");
  REQUIRE(disk.captured);
  CHECK(to_d81(disk) == image);
  const auto saved = written_1581_disk(disk, "disk.hfe");
  REQUIRE(saved.has_value());
  CHECK(saved->extension == "hfe");
  CHECK_FALSE(saved->converted);
  CHECK(to_d81(load_1581_disk(saved->image, "disk.hfe")) == image);
  CHECK(written_1581_disk(load_1581_disk(image, "disk.d81"), "disk.d81")->extension == "d81");
  CHECK_THROWS_AS(load_1581_disk(std::vector<std::uint8_t>(1000), "text.txt"), DiskFormatError);
}
