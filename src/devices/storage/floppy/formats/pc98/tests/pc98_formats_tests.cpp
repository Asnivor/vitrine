// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/pc98/pc98_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string_view>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> numbered(std::size_t bytes) {
  std::vector<std::uint8_t> image(bytes);
  for (std::size_t i = 0; i < bytes; ++i) {
    image[i] = static_cast<std::uint8_t>(i / 128 + i * 7);
  }
  return image;
}

void put32(std::vector<std::uint8_t>& image, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    image[at + i] = static_cast<std::uint8_t>(value >> (i * 8));
  }
}

std::vector<DecodedSector> sectors_of(const Pc98Disk& disk, int cylinder, int head) {
  WeakBitRng rng;
  const auto track = disk.disk.track(cylinder, head);
  return track ? mfm_format::decode_sectors(*track, rng) : std::vector<DecodedSector>{};
}

} // namespace

TEST_CASE("PC-98 disks of plain sectors are told by their size and written back", "[devices][floppy][pc98]") {
  struct Kind {
    std::size_t bytes;
    Pc98Density density;
    std::size_t sectors;
    int cells;
  };
  for (const Kind& kind :
       {Kind{1'261'568, Pc98Density::k2Hd, 8, 166'656}, Kind{1'228'800, Pc98Density::k2Hd, 15, 166'656},
        Kind{1'474'560, Pc98Density::k1440, 18, 200'000}, Kind{737'280, Pc98Density::k2Dd, 9, 100'000},
        Kind{655'360, Pc98Density::k2Dd, 8, 100'000}, Kind{1'021'696, Pc98Density::k2Hd, 26, 166'656}}) {
    CAPTURE(kind.bytes);
    const auto image = numbered(kind.bytes);
    const Pc98Disk disk = read_pc98_disk(image, "hdm");
    CHECK(disk.density == kind.density);
    CHECK(sectors_of(disk, 1, 0).size() == kind.sectors);
    CHECK(disk.disk.track(1, 0)->cell_count() >= kind.cells);
    CHECK(disk.disk.track(1, 0)->cell_count() < kind.cells + 100);
    CHECK(pc98_sectors_from_flux(disk) == image);
  }
  CHECK_THROWS_AS(read_pc98_disk(numbered(1000), "hdm"), DiskFormatError);
}

TEST_CASE("A recording's density is its middling track's, not its longest", "[devices][floppy][pc98]") {
  // Cameltry's original FM Towns disk has tracks of 27,000 bytes among those of 20,800.
  constexpr std::size_t kCylinders = 10;
  std::vector<std::uint8_t> image(15 + 4 + kCylinders * 11);
  std::ranges::copy(std::string_view("HXCMFM"), image.begin());
  image[7] = kCylinders;
  image[9] = 1;
  image[15] = 19;
  for (std::size_t cylinder = 0; cylinder < kCylinders; ++cylinder) {
    const std::size_t bytes = cylinder > 7 ? 27'000 : 20'833;
    const std::size_t entry = 19 + cylinder * 11;
    image[entry] = static_cast<std::uint8_t>(cylinder);
    put32(image, entry + 3, static_cast<std::uint32_t>(bytes));
    put32(image, entry + 7, static_cast<std::uint32_t>(image.size()));
    image.resize(image.size() + bytes, 0x92);
  }
  CHECK(read_pc98_disk(image, "mfm").density == Pc98Density::k2Hd);
}

TEST_CASE("The first track of N88-BASIC's 2HD disks is single density", "[devices][floppy][pc98]") {
  const Pc98Disk disk = read_pc98_disk(numbered(1'021'696), "2hd");
  CHECK(sectors_of(disk, 0, 0).empty());
  WeakBitRng rng;
  const auto sectors = fm_format::decode_sectors(*disk.disk.track(0, 0), rng);
  REQUIRE(sectors.size() == 26);
  CHECK(sectors[0].data.size() == 128);
  // A D88 keeps the density of each track.
  const Pc98Disk again = read_pc98_disk(pc98_d88_from_flux(disk.disk, disk.density), "d88");
  CHECK(again.density == Pc98Density::k2Hd);
  CHECK(holds_the_disk(again.disk, disk.disk));
}

TEST_CASE("An FDI image keeps its header", "[devices][floppy][pc98]") {
  std::vector<std::uint8_t> image(4096);
  put32(image, 4, 0x90);
  put32(image, 8, 4096);
  put32(image, 12, 1'261'568);
  put32(image, 16, 1024);
  put32(image, 20, 8);
  put32(image, 24, 2);
  put32(image, 28, 77);
  const auto sectors = numbered(1'261'568);
  image.insert(image.end(), sectors.begin(), sectors.end());
  const Pc98Disk disk = read_pc98_disk(image, "fdi");
  CHECK(disk.format == Pc98Disk::Format::Fdi);
  CHECK(disk.density == Pc98Density::k2Hd);
  CHECK(sectors_of(disk, 76, 1).size() == 8);
  CHECK(pc98_sectors_from_flux(disk) == image);
}

TEST_CASE("NFD images give each sector as the controller read it", "[devices][floppy][pc98]") {
  const auto header = [](char revision, std::size_t size) {
    std::vector<std::uint8_t> image(size);
    constexpr std::string_view kName = "T98FDDIMAGE.R";
    std::copy(kName.begin(), kName.end(), image.begin());
    image[kName.size()] = static_cast<std::uint8_t>(revision);
    put32(image, 0x110, static_cast<std::uint32_t>(size));
    image[0x114] = 1;
    image[0x115] = 2;
    return image;
  };

  SECTION("the first revision's table has every sector there might be") {
    auto image = header('0', 0x120 + 163 * 26 * 16 + 16);
    for (std::size_t i = 0; i < 163 * 26; ++i) {
      image[0x120 + i * 16] = 0xFF;
    }
    // Track 1 has two: one of 256 bytes, and one of 512 whose data doesn't check.
    const std::size_t entry = 0x120 + 26 * 16;
    const std::vector<std::uint8_t> first{0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0x90};
    const std::vector<std::uint8_t> second{0, 1, 9, 2, 1, 1, 0xB0, 0x40, 0x20, 0x20, 0x90};
    std::ranges::copy(first, image.begin() + static_cast<std::ptrdiff_t>(entry));
    std::ranges::copy(second, image.begin() + static_cast<std::ptrdiff_t>(entry + 16));
    image.insert(image.end(), 256, std::uint8_t{0x11});
    image.insert(image.end(), 512, std::uint8_t{0x22});
    const Pc98Disk disk = read_pc98_disk(image, "nfd");
    CHECK(disk.disk.write_protected);
    CHECK(disk.density == Pc98Density::k2Hd);
    CHECK(sectors_of(disk, 0, 0).empty());
    const auto sectors = sectors_of(disk, 0, 1);
    REQUIRE(sectors.size() == 2);
    CHECK(sectors[0].data == std::vector<std::uint8_t>(256, 0x11));
    CHECK(sectors[0].data_crc_ok);
    CHECK(sectors[1].r == 9);
    CHECK(sectors[1].deleted);
    CHECK_FALSE(sectors[1].data_crc_ok);
  }

  SECTION("the second's can have several readings of one") {
    auto image = header('1', 0x120 + 164 * 4 + 16 + 48);
    const std::size_t track = 0x120 + 164 * 4 + 16;
    put32(image, 0x120, static_cast<std::uint32_t>(track));
    image[track] = 1;     // a sector
    image[track + 2] = 1; // and a diagnostic
    const std::vector<std::uint8_t> sector{0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0x10};
    std::ranges::copy(sector, image.begin() + static_cast<std::ptrdiff_t>(track + 16));
    put32(image, track + 32 + 10, 64);
    image.insert(image.end(), 256, std::uint8_t{0x00});
    image.insert(image.end(), 256, std::uint8_t{0xFF});
    image.insert(image.end(), 64, std::uint8_t{0x33});
    const Pc98Disk disk = read_pc98_disk(image, "nfd");
    CHECK(disk.density == Pc98Density::k2Dd);
    WeakBitRng rng;
    const auto once = mfm_format::decode_sectors(*disk.disk.track(0, 0), rng);
    const auto twice = mfm_format::decode_sectors(*disk.disk.track(0, 0), rng);
    REQUIRE(once.size() == 1);
    REQUIRE(twice.size() == 1);
    CHECK(once[0].data != twice[0].data);
  }

  SECTION("a short file is refused") { CHECK_THROWS_AS(read_pc98_disk(header('0', 0x200), "nfd"), DiskFormatError); }
}

TEST_CASE("A DCP image leaves out the tracks nobody used", "[devices][floppy][pc98]") {
  std::vector<std::uint8_t> image(162);
  image[0] = 0x01;
  image[1 + 3] = 1;
  const auto track = numbered(8192);
  image.insert(image.end(), track.begin(), track.end());
  const Pc98Disk disk = read_pc98_disk(image, "dcu");
  const auto stored = sectors_of(disk, 1, 1);
  REQUIRE(stored.size() == 8);
  CHECK(std::equal(stored[0].data.begin(), stored[0].data.end(), track.begin()));
  const auto empty = sectors_of(disk, 0, 0);
  REQUIRE(empty.size() == 8);
  CHECK(empty[0].data == std::vector<std::uint8_t>(1024, 0xE5));
}
