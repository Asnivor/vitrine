// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/copyqm/copyqm.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> copyqm_sample(std::uint8_t density = 0) {
  std::vector<std::uint8_t> image(133, 0);
  image[0] = 'C';
  image[1] = 'Q';
  image[2] = 0x14;
  image[0x03] = 128; // little-endian sector size
  image[0x10] = 4;   // sectors per track
  image[0x12] = 1;   // two-byte head count: one head
  image[0x59] = density;
  image[0x5B] = 2; // cylinders
  image[0x6F] = 9;
  image[0x71] = 0; // first sector ID: less one
  image[0x74] = 2; // interleave

  constexpr std::string_view kComment = "a comment";
  image[0x6F] = static_cast<std::uint8_t>(kComment.size());
  image.insert(image.end(), kComment.begin(), kComment.end());
  image.insert(image.end(), {0x00, 0x02}); // copy 512 following bytes
  for (int byte = 0; byte < 512; ++byte) {
    // The first 128 bytes are 0x11, the next 128 are 0x21, and so on.
    image.push_back(static_cast<std::uint8_t>(0x11 + (byte / 128) * 16));
  }
  image.insert(image.end(), {0x00, 0xFE, 0x77}); // signed count -512: repeat 0x77
  return image;
}

} // namespace

TEST_CASE("CopyQM good image, compression, density and sector order", "[copyqm]") {
  for (const std::uint8_t density : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
    const auto image = copyqm_sample(density);
    REQUIRE(is_copyqm(image));
    const auto disk = flux_from_copyqm(image);
    CHECK(disk.cylinders() == 2);
    CHECK(disk.sides() == 1);

    for (const int cylinder : {0, 1}) {
      const auto track = disk.track(cylinder, 0);
      REQUIRE(track != nullptr);
      WeakBitRng rng;
      const auto sectors = mfm_format::decode_sectors(*track, rng);
      REQUIRE(sectors.size() == 4);
      CHECK(sectors.front().r == 1);
      CHECK(sectors.front().n == 0); // 128-byte sector
      CHECK(sectors.back().r == 4);
      CHECK(sectors.back().data.size() == 128);
      if (cylinder == 0) {
        CHECK(sectors.front().data == std::vector<std::uint8_t>(128, 0x11));
      } else {
        CHECK(sectors.back().data == std::vector<std::uint8_t>(128, 0x77));
      }
    }
  }
}

TEST_CASE("CopyQM damage is refused or padded only where the format permits", "[copyqm]") {
  CHECK_FALSE(is_copyqm({}));

  auto wrong_signature = copyqm_sample();
  wrong_signature[0] = 'X';
  CHECK_FALSE(is_copyqm(wrong_signature));
  CHECK_THROWS_AS(flux_from_copyqm(wrong_signature), DiskFormatError);

  auto cut = copyqm_sample();
  cut.resize(140);
  CHECK_THROWS_AS(flux_from_copyqm(cut), DiskFormatError);

  cut = copyqm_sample();
  cut.resize(400);
  CHECK(is_copyqm(cut));
  const auto disk = flux_from_copyqm(cut);
  const auto track = disk.track(0, 0);
  REQUIRE(track != nullptr);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE_FALSE(sectors.empty());
  CHECK(sectors.front().data.empty() == false);

  auto bad_geometry = copyqm_sample();
  bad_geometry[0x12] = 3;
  CHECK_FALSE(is_copyqm(bad_geometry));
  CHECK_THROWS_AS(flux_from_copyqm(bad_geometry), DiskFormatError);
}

TEST_CASE("CopyQM every short prefix gives a usable result or a format error", "[copyqm][damage]") {
  const auto image = copyqm_sample();
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span(image).first(length);
    if (is_copyqm(cut)) {
      try {
        const FluxDisk disk = flux_from_copyqm(cut);
        CHECK(disk.cylinders() >= 0);
      } catch (const DiskFormatError&) {
      } catch (...) {
        FAIL("CopyQM cut data raised an exception other than DiskFormatError");
      }
    } else {
      CHECK_THROWS_AS(flux_from_copyqm(cut), DiskFormatError);
    }
  }
}

TEST_CASE("CopyQM geometry words at zero and their largest values", "[copyqm][damage]") {
  auto zero_cylinders = copyqm_sample();
  zero_cylinders[0x5B] = 0;
  CHECK_FALSE(is_copyqm(zero_cylinders));
  CHECK_THROWS_AS(flux_from_copyqm(zero_cylinders), DiskFormatError);

  auto zero_heads = copyqm_sample();
  zero_heads[0x12] = 0;
  zero_heads[0x13] = 0;
  CHECK_FALSE(is_copyqm(zero_heads));

  auto zero_sectors = copyqm_sample();
  zero_sectors[0x10] = 0;
  zero_sectors[0x11] = 0;
  CHECK_FALSE(is_copyqm(zero_sectors));

  auto large_geometry = copyqm_sample();
  large_geometry[0x5B] = 0xFF;
  large_geometry[0x12] = 0xFF;
  large_geometry[0x13] = 0xFF;
  large_geometry[0x10] = 0xFF;
  large_geometry[0x11] = 0xFF;
  large_geometry[0x03] = 0xFF;
  large_geometry[0x04] = 0xFF;
  CHECK_FALSE(is_copyqm(large_geometry));
  CHECK_THROWS_AS(flux_from_copyqm(large_geometry), DiskFormatError);

  auto large_comment = copyqm_sample();
  large_comment[0x6F] = 0xFF;
  large_comment[0x70] = 0xFF;
  CHECK(is_copyqm(large_comment)); // The header's geometry remains valid.
  CHECK_THROWS_AS(flux_from_copyqm(large_comment), DiskFormatError);
}

TEST_CASE("CopyQM empty, uniform and unterminated run data", "[copyqm][damage]") {
  CHECK_FALSE(is_copyqm({}));

  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> uniform(300, fill);
    CHECK_FALSE(is_copyqm(uniform));
  }

  auto cut_run = copyqm_sample();
  cut_run.resize(144);
  cut_run[142] = 0x00;
  cut_run[143] = 0xFE;
  CHECK(is_copyqm(cut_run));
  CHECK_NOTHROW(flux_from_copyqm(cut_run));

  auto zero_repeat = copyqm_sample();
  zero_repeat[142] = 0;
  zero_repeat[143] = 0;
  CHECK(is_copyqm(zero_repeat));
  CHECK_NOTHROW(flux_from_copyqm(zero_repeat));
}

} // namespace vitrine::devices
