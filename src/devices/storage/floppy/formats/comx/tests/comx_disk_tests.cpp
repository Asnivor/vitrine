// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/comx/comx_disk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine::devices;

constexpr std::size_t kOneSide = 71'680;

std::vector<std::uint8_t> pattern(std::size_t size) {
  std::vector<std::uint8_t> out(size);
  for (std::size_t index = 0; index < size; ++index) {
    out[index] = static_cast<std::uint8_t>(index * 7 + index / 128 + index / 2048);
  }
  return out;
}

} // namespace

TEST_CASE("COMX disks go to tracks and back", "[comxdisk]") {
  for (const std::size_t size : {kOneSide, 2 * kOneSide}) {
    const auto image = pattern(size);
    const auto disk = flux_from_comx_disk(image);
    CHECK(disk.cylinders() == kComxDiskCylinders);
    CHECK(disk.sides() == (size == kOneSide ? 1 : 2));
    CHECK(comx_disk_from_flux(disk) == image);
  }
}

TEST_CASE("COMX disk tracks are single density and interleaved", "[comxdisk]") {
  const auto image = pattern(2 * kOneSide);
  const auto disk = flux_from_comx_disk(image);
  const auto track = disk.track(3, 1);
  REQUIRE(track != nullptr);
  WeakBitRng random;
  const auto sectors = fm_format::decode_sectors(*track, random);
  REQUIRE(sectors.size() == kComxDiskSectors);
  CHECK(sectors[1].r == 7);
  CHECK(sectors[1].c == 3);
  CHECK(sectors[1].h == 1);
  CHECK(sectors[1].data_crc_ok);
  CHECK(sectors[1].data[0] == image[(3 * 2 + 1) * 2048 + 7 * 128]);
}

TEST_CASE("Other sizes are not COMX disks", "[comxdisk]") {
  CHECK(is_comx_disk_size(kOneSide));
  CHECK_FALSE(is_comx_disk_size(kOneSide + 1));
  CHECK_THROWS_AS(flux_from_comx_disk(std::vector<std::uint8_t>(kOneSide + 1)), DiskFormatError);
}
