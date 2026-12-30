// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/oric/oric_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <vector>

namespace {

void put_le32(std::vector<std::uint8_t>& d, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) {
    d[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
  }
}

} // namespace

namespace vitrine::devices {

TEST_CASE("Oric formats: MFM_DISK has a 256-byte header and 6400-byte track slots", "[oric][floppy]") {
  std::vector<std::uint8_t> image(256 + 6400);
  std::memcpy(image.data(), "MFM_DISK", 8);
  put_le32(image, 8, 1);
  put_le32(image, 12, 1);
  put_le32(image, 16, 1);
  auto& track = image[256];
  track = 0xA1;
  image[257] = 0xA1;
  image[258] = 0xA1;
  image[259] = 0xFE;
  image[260] = 0;
  image[261] = 0;
  image[262] = 1;
  image[263] = 1;
  image[264] = 0x12;
  image[265] = 0x34;
  image[266] = 0xA1;
  image[267] = 0xA1;
  image[268] = 0xA1;
  image[269] = 0xFB;
  std::fill_n(image.begin() + 270, 128, 0xA5);
  REQUIRE(is_oric_mfm_disk(image));
  const auto disk = flux_from_oric_mfm_disk(image);
  REQUIRE(disk.track(0, 0));
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 1);
  CHECK(sectors[0].c == 0);
  CHECK(sectors[0].h == 0);
  CHECK(sectors[0].r == 1);
  CHECK(sectors[0].n == 1);
  CHECK_FALSE(sectors[0].data_crc_ok);
  // the controller's command for a checksum, left where the checksum should be
  const std::size_t data_crc = 270 + (128U << (image[263] & 3));
  std::fill_n(image.begin() + 264, 2, 0xF7);
  std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(data_crc), 2, 0xF7);
  const auto filled = mfm_format::decode_sectors(*flux_from_oric_mfm_disk(image).track(0, 0), rng);
  REQUIRE(filled.size() == 1);
  CHECK(filled[0].id_crc_ok);
  CHECK(filled[0].data_crc_ok);
}

TEST_CASE("Oric formats: ORICDISK is sectors in track order and Jasmin is interleaved", "[oric][floppy]") {
  std::vector<std::uint8_t> old(256 + 17 * 256);
  std::memcpy(old.data(), "ORICDISK", 8);
  put_le32(old, 8, 1);
  put_le32(old, 12, 1);
  put_le32(old, 16, 17);
  old[256] = 0x11;
  old.back() = 0xEE;
  REQUIRE(is_oric_old_disk(old));
  const auto old_disk = flux_from_oric_old_disk(old);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*old_disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 17);
  CHECK(sectors.front().r == 1);
  CHECK(sectors.front().data[0] == 0x11);
  CHECK(sectors.back().r == 17);

  std::vector<std::uint8_t> jasmin(41u * 17u * 256u);
  jasmin[0] = 0x33;
  jasmin[256 * (6 * 1 % 17)] = 0x44; // sector 6 is laid out first in track 1
  REQUIRE(is_oric_jasmin_raw(jasmin));
  const auto jasmin_disk = flux_from_oric_jasmin_raw(jasmin);
  REQUIRE(jasmin_disk.track(1, 0));
  CHECK(mfm_format::decode_sectors(*jasmin_disk.track(1, 0), rng).size() == 17);
}

TEST_CASE("Oric formats: MFM writer and damaged inputs", "[oric][floppy]") {
  FluxDisk disk;
  disk.declare_geometry(1, 1);
  std::vector<TrackSector> track;
  TrackSector sector;
  sector.c = 0;
  sector.h = 0;
  sector.r = 1;
  sector.n = 1;
  sector.data.assign(256, 0xA5);
  track.push_back(sector);
  disk.set_track(0, 0, mfm_format::build_standard_track(track, 38));
  const auto image = oric_mfm_disk_from_flux(disk);
  REQUIRE(image.size() == 256 + 6400);
  CHECK(std::memcmp(image.data(), "MFM_DISK", 8) == 0);
  CHECK(load_oric_disk(image).track(0, 0));

  CHECK_FALSE(is_oric_disk(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(load_oric_disk({}), DiskFormatError);
  auto cut = std::vector<std::uint8_t>(256 + 6400);
  std::memcpy(cut.data(), "MFM_DISK", 8);
  cut.resize(300);
  CHECK_FALSE(is_oric_disk(cut));
  CHECK_THROWS_AS(flux_from_oric_mfm_disk(cut), DiskFormatError);
  CHECK_THROWS_AS(flux_from_oric_jasmin_raw(std::vector<std::uint8_t>(178)), DiskFormatError);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("Oric formats: MFM_DISK rejects invalid geometry and ORICDISK rejects invalid counts", "[oric][floppy]") {
  std::vector<std::uint8_t> mfm(256);
  std::memcpy(mfm.data(), "MFM_DISK", 8);
  put_le32(mfm, 8, 0);
  put_le32(mfm, 12, 1);
  CHECK_FALSE(is_oric_mfm_disk(mfm));
  put_le32(mfm, 8, 3);
  CHECK_FALSE(is_oric_mfm_disk(mfm));
  put_le32(mfm, 8, 1);
  put_le32(mfm, 12, 101);
  CHECK_FALSE(is_oric_mfm_disk(mfm));

  std::vector<std::uint8_t> old(256);
  std::memcpy(old.data(), "ORICDISK", 8);
  put_le32(old, 8, 1);
  put_le32(old, 12, 1);
  put_le32(old, 16, 0);
  CHECK_FALSE(is_oric_old_disk(old));
  put_le32(old, 16, 20);
  CHECK_FALSE(is_oric_old_disk(old));
  put_le32(old, 16, 17);
  CHECK(is_oric_old_disk(old));
}

TEST_CASE("Oric formats: ORICDISK sectors keep track and side addresses", "[oric][floppy]") {
  std::vector<std::uint8_t> old(256 + 2 * 2 * 17 * 256);
  std::memcpy(old.data(), "ORICDISK", 8);
  put_le32(old, 8, 2);
  put_le32(old, 12, 2);
  put_le32(old, 16, 17);
  const std::size_t side_one_track_one = static_cast<std::size_t>(256) + (1 * 2 * 17 + 1 * 17) * 256;
  old[side_one_track_one] = 0x71;
  old.back() = 0x72;

  const FluxDisk disk = flux_from_oric_old_disk(old);
  WeakBitRng rng;
  const auto side_one = mfm_format::decode_sectors(*disk.track(1, 1), rng);
  REQUIRE(side_one.size() == 17);
  CHECK(side_one.front().c == 1);
  CHECK(side_one.front().h == 1);
  CHECK(side_one.front().r == 1);
  CHECK(side_one.front().data[0] == 0x71);
}

TEST_CASE("Oric formats: cuts at the header and track slot boundaries stay usable or throw", "[oric][floppy][damage]") {
  std::vector<std::uint8_t> mfm(256 + 6400);
  std::memcpy(mfm.data(), "MFM_DISK", 8);
  put_le32(mfm, 8, 1);
  put_le32(mfm, 12, 1);
  put_le32(mfm, 16, 1);
  for (const std::size_t length : {std::size_t{8}, std::size_t{255}, std::size_t{256}, std::size_t{257},
                                   std::size_t{6250}, std::size_t{6655}, std::size_t{6656}}) {
    std::vector<std::uint8_t> cut = mfm;
    cut.resize(length);
    if (is_oric_disk(cut)) {
      CHECK_NOTHROW(load_oric_disk(cut));
    } else {
      CHECK_THROWS_AS(load_oric_disk(cut), DiskFormatError);
    }
  }
}

TEST_CASE("Oric formats: zero FF empty and largest Jasmin inputs are rejected or incomplete",
          "[oric][floppy][damage]") {
  CHECK_FALSE(is_oric_disk(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(load_oric_disk(std::vector<std::uint8_t>{}), DiskFormatError);
  for (const std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(512, byte);
    CHECK_FALSE(is_oric_disk(image));
  }
  std::vector<std::uint8_t> jasmin(41u * 17u * 256u);
  CHECK(is_oric_jasmin_raw(jasmin));
  CHECK(jasmin.size() == 178'432);
  CHECK_FALSE(is_oric_jasmin_raw(std::vector<std::uint8_t>(178'431)));
  CHECK_FALSE(is_oric_jasmin_raw(std::vector<std::uint8_t>(178'433)));
  CHECK_THROWS_AS(flux_from_oric_jasmin_raw(std::vector<std::uint8_t>(178'431)), DiskFormatError);
}

TEST_CASE("Oric formats: geometry fields reject zero and extreme values", "[oric][floppy][damage]") {
  std::vector<std::uint8_t> mfm(256);
  std::memcpy(mfm.data(), "MFM_DISK", 8);
  put_le32(mfm, 8, 0);
  put_le32(mfm, 12, 0);
  CHECK_FALSE(is_oric_mfm_disk(mfm));
  put_le32(mfm, 8, UINT32_MAX);
  put_le32(mfm, 12, UINT32_MAX);
  CHECK_FALSE(is_oric_mfm_disk(mfm));

  std::vector<std::uint8_t> old(256);
  std::memcpy(old.data(), "ORICDISK", 8);
  put_le32(old, 8, UINT32_MAX);
  put_le32(old, 12, UINT32_MAX);
  put_le32(old, 16, UINT32_MAX);
  CHECK_FALSE(is_oric_old_disk(old));
  put_le32(old, 8, 0);
  put_le32(old, 12, 0);
  put_le32(old, 16, 0);
  CHECK_FALSE(is_oric_old_disk(old));
}

TEST_CASE("Oric formats: a missing MFM track slot is left unformatted", "[oric][floppy][damage]") {
  std::vector<std::uint8_t> mfm(256 + 6400);
  std::memcpy(mfm.data(), "MFM_DISK", 8);
  put_le32(mfm, 8, 2);
  put_le32(mfm, 12, 100);
  put_le32(mfm, 16, 1);
  const auto disk = flux_from_oric_mfm_disk(mfm);
  CHECK(disk.cylinders() == 100);
  CHECK(disk.sides() == 2);
  CHECK(disk.track(99, 1) == nullptr);
}

} // namespace vitrine::devices
