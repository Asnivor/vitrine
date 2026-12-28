// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cgd/cgd.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {
namespace {

void put32(std::vector<std::uint8_t>& image, std::size_t at, std::uint32_t value) {
  for (int byte = 0; byte < 4; ++byte) {
    image[at + static_cast<std::size_t>(byte)] = static_cast<std::uint8_t>(value >> (8 * byte));
  }
}

std::vector<std::uint8_t> cgd_sample(std::uint32_t tracks = 35, std::uint32_t sides = 1) {
  constexpr std::size_t kBase = 80 + 4 * 256;
  std::vector<std::uint8_t> image(kBase + tracks * sides * 18 * 256, 0);
  put32(image, 0, tracks);
  put32(image, 4, sides);
  put32(image, 8, 18);
  put32(image, 12, 256);
  for (std::size_t chunk = 0; chunk < tracks * sides * 18; ++chunk) {
    image[kBase + chunk * 256] = static_cast<std::uint8_t>(chunk);
  }
  return image;
}

} // namespace

TEST_CASE("CGD sectors have geometry, numbers and directory deleted marks", "[cgd]") {
  for (const std::uint32_t sides : {std::uint32_t{1}, std::uint32_t{2}}) {
    const auto image = cgd_sample(35, sides);
    REQUIRE(is_cgd(image));
    const auto disk = flux_from_cgd(image);
    CHECK(disk.cylinders() == 35);
    CHECK(disk.sides() == static_cast<int>(sides));

    const auto track = disk.track(18, 0);
    REQUIRE(track != nullptr);
    WeakBitRng rng;
    const auto sectors = mfm_format::decode_sectors(*track, rng);
    REQUIRE(sectors.size() == 18);
    CHECK(sectors.front().r == 0);
    CHECK(sectors.front().n == 1);
    CHECK(sectors.front().deleted);
    CHECK(sectors.back().r == 17);

    const auto first = disk.track(0, 0);
    REQUIRE(first != nullptr);
    CHECK_FALSE(mfm_format::decode_sectors(*first, rng).front().deleted);
  }

  auto extra = cgd_sample();
  extra.resize(extra.size() + 18 * 256);
  const auto disk = flux_from_cgd(extra);
  CHECK(disk.cylinders() == 36);
}

TEST_CASE("CGD rejects empty, truncated and invalid headings", "[cgd]") {
  CHECK_FALSE(is_cgd({}));

  auto cut = cgd_sample();
  cut.pop_back();
  CHECK_FALSE(is_cgd(cut));
  CHECK_THROWS_AS(flux_from_cgd(cut), DiskFormatError);

  auto bad_tracks = cgd_sample();
  put32(bad_tracks, 0, 34);
  CHECK_FALSE(is_cgd(bad_tracks));
  CHECK_THROWS_AS(flux_from_cgd(bad_tracks), DiskFormatError);

  auto bad_sides = cgd_sample();
  put32(bad_sides, 4, 3);
  CHECK_FALSE(is_cgd(bad_sides));

  auto bad_sector = cgd_sample();
  put32(bad_sector, 8, 17);
  CHECK_FALSE(is_cgd(bad_sector));
}

TEST_CASE("CGD is false for every cut in the first header bytes", "[cgd][damage]") {
  const auto image = cgd_sample();
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    CHECK_FALSE(is_cgd(cut));
  }
  for (std::size_t length = 0; length <= 300 && length <= image.size(); ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    try {
      (void)flux_from_cgd(cut);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A cut CGD header asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A cut CGD header asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A cut CGD header read outside the file.");
    }
  }
}

TEST_CASE("CGD payload cuts and missing sectors become bounded tracks", "[cgd][damage]") {
  auto image = cgd_sample(35, 1);
  const auto disk = flux_from_cgd(image);
  REQUIRE(disk.track(34, 0) != nullptr);
  const auto track = disk.track(34, 0);
  WeakBitRng rng;
  CHECK(mfm_format::decode_sectors(*track, rng).size() <= 18);
  for (std::size_t length = image.size() - 300; length <= image.size(); ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    try {
      const auto partial = flux_from_cgd(cut);
      CHECK(partial.cylinders() >= 35);
    } catch (const DiskFormatError&) {
    } catch (const std::bad_alloc&) {
      FAIL("A cut CGD payload asked for bad_alloc.");
    } catch (const std::length_error&) {
      FAIL("A cut CGD payload asked for length_error.");
    } catch (const std::out_of_range&) {
      FAIL("A cut CGD payload read outside the file.");
    }
  }
}

TEST_CASE("Empty, all-zero and all-FF CGD input is not a disk", "[cgd][damage]") {
  const std::vector<std::uint8_t> empty{};
  const std::vector<std::uint8_t> zero(300, 0);
  const std::vector<std::uint8_t> ff(300, 0xff);
  CHECK_FALSE(is_cgd(empty));
  CHECK_FALSE(is_cgd(zero));
  CHECK_FALSE(is_cgd(ff));
  CHECK_THROWS_AS(flux_from_cgd(empty), DiskFormatError);
  CHECK_THROWS_AS(flux_from_cgd(zero), DiskFormatError);
  CHECK_THROWS_AS(flux_from_cgd(ff), DiskFormatError);
}

} // namespace vitrine::devices
