// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/fm11/fm11_raw.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kPacked = 1'021'696;
constexpr std::size_t kEven = 1'025'024;

std::vector<std::uint8_t> pattern(std::size_t size) {
  std::vector<std::uint8_t> image(size);
  for (std::size_t place = 0; place < size; ++place) {
    image[place] = static_cast<std::uint8_t>(place * 7 + (place >> 8));
  }
  return image;
}

} // namespace

TEST_CASE("FM-11 2HD images: the first track is in FM, the others in MFM", "[fm11raw]") {
  const auto image = pattern(kPacked);
  REQUIRE(is_fm11_raw(image));
  const FluxDisk disk = flux_from_fm11_raw(image);
  CHECK(disk.cylinders() == 77);
  CHECK(is_high_density(disk));

  WeakBitRng rng;
  const auto first = fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(first.size() == 26);
  CHECK(first[25].data == std::vector<std::uint8_t>(image.begin() + 25 * 128, image.begin() + 26 * 128));
  CHECK(mfm_format::decode_sectors(*disk.track(0, 0), rng).empty());

  const auto second = mfm_format::decode_sectors(*disk.track(0, 1), rng);
  REQUIRE(second.size() == 26);
  CHECK(second[0].data == std::vector<std::uint8_t>(image.begin() + 26 * 128, image.begin() + 26 * 128 + 256));
  const auto last = mfm_format::decode_sectors(*disk.track(76, 1), rng);
  REQUIRE(last.size() == 26);
  CHECK(last[25].data == std::vector<std::uint8_t>(image.end() - 256, image.end()));
}

TEST_CASE("FM-11 2HD images: short sectors that take 256 bytes", "[fm11raw]") {
  const auto image = pattern(kEven);
  const FluxDisk disk = flux_from_fm11_raw(image);
  WeakBitRng rng;
  const auto first = fm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(first.size() == 26);
  CHECK(first[1].data == std::vector<std::uint8_t>(image.begin() + 256, image.begin() + 256 + 128));
  CHECK_THROWS_AS(flux_from_fm11_raw(std::span(image).first(kEven - 1)), DiskFormatError);
}

TEST_CASE("FM-11 2HD images: a D88 of one says that it is 2HD and keeps both densities", "[fm11raw][d88]") {
  constexpr std::size_t kMedia = 0x1B;
  constexpr std::uint8_t k2Hd = 0x20;
  const FluxDisk disk = flux_from_fm11_raw(pattern(kPacked));
  const auto image = d88_from_flux(disk);
  CHECK(image[kMedia] == k2Hd);
  const FluxDisk again = flux_from_d88(image);
  CHECK(is_high_density(again));
  CHECK(holds_the_disk(again, disk));
  CHECK_FALSE(is_high_density(flux_from_2d(std::vector<std::uint8_t>(kSharp2DBytes))));
}

namespace vitrine::devices {

TEST_CASE("FM-11 damage: every short prefix is rejected", "[fm11raw][damage]") {
  const auto image = pattern(kPacked);
  for (std::size_t length = 0; length <= 400; ++length) {
    const auto prefix = std::span(image).first(length);
    CHECK_FALSE(is_fm11_raw(prefix));
    CHECK_THROWS_AS(flux_from_fm11_raw(prefix), DiskFormatError);
  }
}

TEST_CASE("FM-11 damage: size arithmetic rejects lengths at both boundaries", "[fm11raw][damage]") {
  CHECK(is_fm11_raw(pattern(kPacked)));
  CHECK(is_fm11_raw(pattern(kEven)));
  CHECK_FALSE(is_fm11_raw(pattern(kPacked - 1)));
  CHECK_FALSE(is_fm11_raw(pattern(kPacked + 1)));
  CHECK_FALSE(is_fm11_raw(pattern(kEven - 1)));
  CHECK_FALSE(is_fm11_raw(pattern(kEven + 1)));
  CHECK_THROWS_AS(flux_from_fm11_raw(pattern(kPacked + 1)), DiskFormatError);
  CHECK_THROWS_AS(flux_from_fm11_raw(pattern(kEven + 1)), DiskFormatError);
}

} // namespace vitrine::devices
