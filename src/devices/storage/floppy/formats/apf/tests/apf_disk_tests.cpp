// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apf/apf_disk.h"

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

TEST_CASE("APF disk: an image there and back", "[apf_disk]") {
  std::vector<std::uint8_t> image(kApfDiskTracks * kApfTrackSize);
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index * 7 + index / kApfSectorSize);
  }
  const FluxDisk disk = flux_from_apf_disk(image);
  WeakBitRng random;
  const auto sectors = fm_format::decode_sectors(*disk.track(33, 0), random);
  REQUIRE(sectors.size() == 8);
  CHECK(sectors.front().r == 1);
  CHECK(sectors.back().r == 8);
  CHECK(sectors.back().c == 33);
  CHECK(sectors.back().data_crc_ok);
  CHECK(apf_disk_from_flux(disk) == image);
}

TEST_CASE("APF disk: other sizes are refused", "[apf_disk]") {
  CHECK(is_apf_disk(40 * kApfTrackSize));
  CHECK_FALSE(is_apf_disk(36 * kApfTrackSize));
  CHECK_THROWS_AS(flux_from_apf_disk(std::vector<std::uint8_t>(1000)), DiskFormatError);
}

TEST_CASE("APF disk: every short prefix is refused or gives a usable disk", "[apf_disk][damage]") {
  std::vector<std::uint8_t> image(kApfDiskTracks * kApfTrackSize);
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index * 3);
  }
  for (std::size_t length = 0; length < 300; ++length) {
    const auto prefix = std::span<const std::uint8_t>(image).first(length);
    if (!is_apf_disk(length)) {
      CHECK_THROWS_AS(flux_from_apf_disk(prefix), DiskFormatError);
    } else {
      CHECK(flux_from_apf_disk(prefix).track(0, 0) != nullptr);
    }
  }
}

TEST_CASE("APF disk: cuts through a sector leave no exception escape", "[apf_disk][damage]") {
  std::vector<std::uint8_t> image(kApfDiskTracks * kApfTrackSize, 0xA5);
  for (std::size_t length = kApfTrackSize; length < kApfTrackSize + kApfSectorSize; ++length) {
    const auto cut = std::span<const std::uint8_t>(image).first(length);
    if (is_apf_disk(length)) {
      CHECK(flux_from_apf_disk(cut).cylinders() == kApfDiskTracks);
    } else {
      CHECK_THROWS_AS(flux_from_apf_disk(cut), DiskFormatError);
    }
  }
}

TEST_CASE("APF disk: zero, FF and empty data are not accepted unless their size is a supported track count",
          "[apf_disk][damage]") {
  for (std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    for (std::size_t tracks :
         {std::size_t{0}, std::size_t{34}, std::size_t{35}, std::size_t{40}, std::size_t{36}, std::size_t{41}}) {
      std::vector<std::uint8_t> image(tracks * kApfTrackSize, byte);
      CHECK(is_apf_disk(image.size()) == (tracks == 34 || tracks == 35 || tracks == 40));
      if (is_apf_disk(image.size())) {
        CHECK(flux_from_apf_disk(image).cylinders() == static_cast<int>(tracks));
      } else {
        CHECK_THROWS_AS(flux_from_apf_disk(image), DiskFormatError);
      }
    }
  }
  const std::vector<std::uint8_t> empty;
  CHECK_FALSE(is_apf_disk(empty.size()));
  CHECK_THROWS_AS(flux_from_apf_disk(empty), DiskFormatError);
}
