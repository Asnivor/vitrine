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
