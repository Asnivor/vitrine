// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("Sharp 2D sectors survive conversion to D88 and back", "[x1][d88]") {
  std::vector<std::uint8_t> raw(kSharp2DBytes);
  raw.front() = 1;
  raw[4096] = 2;
  raw.back() = 3;
  auto disk = flux_from_2d(raw);
  disk.write_protected = true;
  auto image = d88_from_flux(disk);
  REQUIRE(is_known_disk_image(image));
  const auto loaded = load_disk_image(image);
  CHECK(loaded.write_protected);
  CHECK(sharp_2d_from_flux(loaded) == raw);
  image[0x23] = 0xFF;
  CHECK_THROWS_AS(flux_from_d88(image), DiskFormatError);
  CHECK_THROWS_AS(flux_from_2d(image), DiskFormatError);
}

TEST_CASE("D88 keeps a track's sectors before a damaged sector header", "[d88]") {
  // As MZ-2500 Excite Bike's track 6: a good sector, one with no data (status A0), then garbage where the next sector
  // header should be, whose data size runs past the file. The good sector stays readable; the image no longer fails
  // to open (MAME's reader stops at the same point).
  constexpr std::size_t kTrack = 0x2B0;
  std::vector<std::uint8_t> image(kTrack + 16 + 256 + 16 + 16);
  const auto put16 = [&](std::size_t at, unsigned v) {
    image[at] = static_cast<std::uint8_t>(v);
    image[at + 1] = static_cast<std::uint8_t>(v >> 8);
  };
  image[0x20] = static_cast<std::uint8_t>(kTrack);
  image[0x21] = static_cast<std::uint8_t>(kTrack >> 8);
  std::size_t at = kTrack;
  image[at + 2] = 1; // C 0, H 0, R 1, N 1
  image[at + 3] = 1;
  put16(at + 4, 3); // the track claims three sectors
  put16(at + 14, 256);
  for (std::size_t i = 0; i < 256; ++i) {
    image[at + 16 + i] = static_cast<std::uint8_t>(i);
  }
  at += 16 + 256;
  image[at + 2] = 2;
  image[at + 3] = 1;
  put16(at + 4, 3);
  image[at + 8] = 0xA0; // no data
  at += 16;
  image[at] = 0xBA; // garbage
  put16(at + 14, 0xB8B6);
  const auto size = image.size();
  for (int i = 0; i < 4; ++i) {
    image[0x1C + i] = static_cast<std::uint8_t>(size >> (8 * i));
  }
  REQUIRE(is_d88(image));
  const auto disk = flux_from_d88(image);
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE_FALSE(sectors.empty());
  CHECK(sectors[0].r == 1);
  REQUIRE(sectors[0].data.size() == 256);
  CHECK(sectors[0].data[255] == 255);
}
