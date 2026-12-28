// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/comx/comx_disk.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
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

namespace vitrine::devices {

TEST_CASE("COMX prefixes give an exact-size result or a format error", "[comxdisk][damage]") {
  const auto image = pattern(kOneSide);
  for (std::size_t length = 0; length <= 300; ++length) {
    try {
      const auto disk = flux_from_comx_disk(std::span<const std::uint8_t>(image.data(), length));
      CHECK(disk.cylinders() == kComxDiskCylinders);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A cut COMX disk asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A cut COMX disk asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A cut COMX disk read outside the file.");
    }
  }
}

TEST_CASE("COMX size boundaries at zero and the limits are exact", "[comxdisk][damage]") {
  for (const std::size_t size : {std::size_t{0}, std::size_t{1}, kOneSide - 1, kOneSide, kOneSide + 1, 2 * kOneSide - 1,
                                 2 * kOneSide, 2 * kOneSide + 1}) {
    const bool exact = size == kOneSide || size == 2 * kOneSide;
    CHECK(is_comx_disk_size(size) == exact);
  }
  CHECK_THROWS_AS(flux_from_comx_disk(std::vector<std::uint8_t>(0)), DiskFormatError);
  CHECK_THROWS_AS(flux_from_comx_disk(std::vector<std::uint8_t>(kOneSide - 1)), DiskFormatError);
  CHECK_THROWS_AS(flux_from_comx_disk(std::vector<std::uint8_t>(2 * kOneSide + 1)), DiskFormatError);
}

TEST_CASE("COMX empty, all-zero and all-FF disks remain bounded", "[comxdisk][damage]") {
  const std::vector<std::uint8_t> empty{};
  CHECK_FALSE(is_comx_disk_size(empty.size()));
  CHECK_THROWS_AS(flux_from_comx_disk(empty), DiskFormatError);

  const std::vector<std::uint8_t> zero(kOneSide, 0);
  const std::vector<std::uint8_t> ff(kOneSide, 0xff);
  const auto zero_disk = flux_from_comx_disk(zero);
  const auto ff_disk = flux_from_comx_disk(ff);
  CHECK(comx_disk_from_flux(zero_disk).size() == kOneSide);
  CHECK(comx_disk_from_flux(ff_disk).size() == kOneSide);
  CHECK(comx_disk_from_flux(zero_disk)[0] == 0);
  CHECK(comx_disk_from_flux(ff_disk)[0] == 0xff);
}

TEST_CASE("COMX two-side round trips at maximum sector offsets", "[comxdisk][damage]") {
  std::vector<std::uint8_t> image(2 * kOneSide, 0);
  image[2 * kComxDiskCylinders * kComxDiskSectors * kComxDiskSectorBytes - 1] = 0xff;
  const auto disk = flux_from_comx_disk(image);
  const auto again = comx_disk_from_flux(disk);
  REQUIRE(again.size() == image.size());
  CHECK(again.back() == 0xff);
  CHECK(again[0] == 0);
}

} // namespace vitrine::devices
