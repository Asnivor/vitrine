// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

std::vector<std::uint8_t> raw_disk() {
  std::vector<std::uint8_t> image(kX68000DiskBytes);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i / 1024 * 7 + i % 251);
  }
  return image;
}

std::vector<std::uint8_t> dim_disk() {
  std::vector<std::uint8_t> image(256);
  std::fill_n(image.begin() + 1, 154, std::uint8_t{1});
  constexpr std::string_view kText = "DIFC HEADER";
  std::copy(kText.begin(), kText.end(), image.begin() + 0xAB);
  const auto raw = raw_disk();
  image.insert(image.end(), raw.begin(), raw.end());
  return image;
}

} // namespace

TEST_CASE("X68000 formats: XDF is 77 cylinders, two heads and eight 1024-byte sectors", "[x68000][floppy]") {
  const auto raw = raw_disk();
  REQUIRE(raw.size() == 1261568);
  const auto disk = flux_from_xdf(raw);
  CHECK(disk.cylinders() == 77);
  CHECK(disk.sides() == 2);
  REQUIRE(disk.track(76, 1));
  CHECK(disk.track(76, 1)->cell_count() == k2HdRevolutionCells);
  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*disk.track(76, 1), rng);
  REQUIRE(sectors.size() == 8);
  CHECK(sectors.front().c == 76);
  CHECK(sectors.front().h == 1);
  CHECK(sectors.front().r == 1);
  CHECK(sectors.front().n == 3);
  REQUIRE(sectors.front().data.size() == 1024);
  CHECK(sectors.front().data.front() == raw[76 * 2 * 8192 + 8192]);
  CHECK(sectors.back().r == 8);
  CHECK(sectors.back().data.back() == raw.back());
  CHECK(xdf_from_flux(disk) == raw);
}

TEST_CASE("X68000 formats: DIM header and track flags control stored tracks", "[x68000][floppy]") {
  const auto dim = dim_disk();
  REQUIRE(is_dim(dim));
  const auto disk = flux_from_dim(dim);
  REQUIRE(disk.track(76, 1));
  CHECK(disk.track(76, 1)->cell_count() == k2HdRevolutionCells);
  CHECK(dim_from_flux(disk, dim) == dim);

  std::vector<std::uint8_t> short_dim(256 + 8192 - 1);
  short_dim[0] = 0;
  std::copy_n(dim.begin() + 0xAB, 11, short_dim.begin() + 0xAB);
  short_dim[1] = 1;
  REQUIRE(is_dim(short_dim));
  const auto short_disk = flux_from_dim(short_dim);
  CHECK(short_disk.track(0, 0));
  CHECK(short_disk.track(76, 1)); // unflagged tracks read as E5-filled tracks

  CHECK_FALSE(is_dim(raw_disk()));
  auto unknown = dim;
  unknown[0] = 0x55;
  CHECK_THROWS_AS(flux_from_dim(unknown), DiskFormatError);
  CHECK_THROWS_AS(flux_from_xdf(std::vector<std::uint8_t>(1261567)), DiskFormatError);
  CHECK_THROWS_AS(flux_from_xdf({}), DiskFormatError);
}

TEST_CASE("X68000 formats: cut DIM and wrong headers are rejected", "[x68000][floppy]") {
  auto cut = dim_disk();
  cut.resize(256 + 8192);
  CHECK_THROWS_AS(flux_from_dim(cut), DiskFormatError);
  cut = dim_disk();
  cut[0xAB] = 'X';
  CHECK_FALSE(is_dim(cut));
  CHECK_THROWS_AS(flux_from_dim(cut), DiskFormatError);
}

TEST_CASE("X68000 formats: every short XDF prefix is refused", "[x68000][floppy][damage]") {
  const auto image = raw_disk();
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    CHECK_THROWS_AS(flux_from_xdf(cut), DiskFormatError);
  }
  CHECK_THROWS_AS(flux_from_xdf(std::vector<std::uint8_t>{}), DiskFormatError);
}

TEST_CASE("X68000 formats: exact-size zero and FF XDF images remain usable", "[x68000][floppy][damage]") {
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> image(kX68000DiskBytes, value);
    const FluxDisk disk = flux_from_xdf(image);
    CHECK(disk.cylinders() == kX68000Disk.cylinders);
    CHECK(disk.sides() == kX68000Disk.heads);
    CHECK(disk.track(0, 0));
    CHECK(disk.track(76, 1));
  }
}

TEST_CASE("X68000 formats: every short DIM prefix is refused", "[x68000][floppy][damage]") {
  const auto image = dim_disk();
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    CHECK_THROWS_AS(flux_from_dim(cut), DiskFormatError);
  }

  std::vector<std::uint8_t> short_dim(256 + 8192 - 1);
  short_dim[0] = 0;
  std::copy_n(image.begin() + 0xAB, 11, short_dim.begin() + 0xAB);
  short_dim[1] = 1;
  CHECK_THROWS_AS(flux_from_dim(short_dim), DiskFormatError);
}

TEST_CASE("X68000 formats: zero and unknown DIM types are bounded", "[x68000][floppy][damage]") {
  auto dim = dim_disk();
  dim[0] = 0;
  REQUIRE(is_dim(dim));
  const FluxDisk zero_type = flux_from_dim(dim);
  CHECK(zero_type.cylinders() == 77);
  CHECK(zero_type.sides() == 2);

  dim[0] = 0xFF;
  CHECK(is_dim(dim));
  CHECK_THROWS_AS(flux_from_dim(dim), DiskFormatError);
}

TEST_CASE("X68000 formats: DIM track flags choose stored or blank tracks", "[x68000][floppy][damage]") {
  const auto image = dim_disk();
  std::vector<std::uint8_t> short_dim(256 + 8192);
  short_dim[0] = 0;
  std::copy_n(image.begin() + 0xAB, 11, short_dim.begin() + 0xAB);
  short_dim[1] = 1;
  short_dim[2] = 0;

  const FluxDisk disk = flux_from_dim(short_dim);
  CHECK(disk.track(0, 0));
  CHECK(disk.track(0, 1));
  CHECK(disk.track(76, 1));
}

} // namespace vitrine::devices
