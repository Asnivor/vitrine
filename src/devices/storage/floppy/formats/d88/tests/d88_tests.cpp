// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

constexpr std::size_t kD88Header = 0x2B0;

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

TEST_CASE("D88 header length and media bytes are all checked", "[d88]") {
  std::vector<std::uint8_t> image(kD88Header);
  for (int i = 0; i < 4; ++i) {
    image[0x1C + i] = static_cast<std::uint8_t>(kD88Header >> (8 * i));
  }
  image[0x1B] = 0;
  REQUIRE(is_d88(image));

  image[0x1C] = static_cast<std::uint8_t>(kD88Header - 1);
  CHECK_FALSE(is_d88(image));
  image[0x1C] = static_cast<std::uint8_t>(kD88Header);
  image[0x1B] = 0x50;
  CHECK_FALSE(is_d88(image));
  CHECK_FALSE(is_d88(std::span<const std::uint8_t>(image.data(), kD88Header - 1)));
}

TEST_CASE("D88 declares write protection and its two-sided geometry", "[d88]") {
  std::vector<std::uint8_t> image(kD88Header);
  for (int i = 0; i < 4; ++i) {
    image[0x1C + i] = static_cast<std::uint8_t>(kD88Header >> (8 * i));
  }
  image[0x1A] = 0x10;
  image[0x1B] = 0x20;
  REQUIRE(is_d88(image));
  const auto disk = flux_from_d88(image);
  CHECK(disk.write_protected);
  CHECK(disk.cylinders() == 80);
  CHECK(disk.sides() == 2);

  image[0x1B] = 0x30;
  REQUIRE(is_d88(image));
  const auto single = flux_from_d88(image);
  CHECK(single.cylinders() == 40);
  CHECK(single.sides() == 1);
}

TEST_CASE("D88 concatenated volumes split at each declared length", "[d88]") {
  const auto volume = [] {
    std::vector<std::uint8_t> image(kD88Header);
    for (int i = 0; i < 4; ++i) {
      image[0x1C + i] = static_cast<std::uint8_t>(kD88Header >> (8 * i));
    }
    return image;
  };
  std::vector<std::uint8_t> one = volume();
  one[0] = 'A';
  std::vector<std::uint8_t> two = volume();
  two[0] = 'B';
  std::vector<std::uint8_t> file;
  file.insert(file.end(), one.begin(), one.end());
  file.insert(file.end(), two.begin(), two.end());

  const auto disks = joined_d88(file);
  REQUIRE(disks.size() == 2);
  CHECK(disks[0].size() == kD88Header);
  CHECK(disks[0][0] == 'A');
  CHECK(disks[1].size() == kD88Header);
  CHECK(disks[1][0] == 'B');
  file.push_back(0);
  CHECK(joined_d88(file).empty());
}

TEST_CASE("D88 broken VFMAN sector count 0x1000 means sixteen entries", "[d88]") {
  constexpr std::size_t kTrack = kD88Header;
  std::vector<std::uint8_t> image(kTrack + 16 + 256);
  const auto put16 = [&](std::size_t at, unsigned value) {
    image[at] = static_cast<std::uint8_t>(value);
    image[at + 1] = static_cast<std::uint8_t>(value >> 8);
  };
  const auto put32 = [&](std::size_t at, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
      image[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  };
  image[0x1B] = 0;
  put32(0x1C, static_cast<std::uint32_t>(image.size()));
  put32(0x20, static_cast<std::uint32_t>(kTrack));
  image[kTrack] = 0;
  image[kTrack + 1] = 0;
  image[kTrack + 2] = 1;
  image[kTrack + 3] = 1;
  put16(kTrack + 4, 0x1000);
  image[kTrack + 6] = 0;
  image[kTrack + 8] = 0;
  put16(kTrack + 14, 256);

  REQUIRE(is_d88(image));
  const auto disk = flux_from_d88(image);
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors[0].c == 0);
  CHECK(sectors[0].h == 0);
  CHECK(sectors[0].r == 1);
  CHECK(sectors[0].n == 1);
  CHECK(sectors[0].data.size() == 256);
}
