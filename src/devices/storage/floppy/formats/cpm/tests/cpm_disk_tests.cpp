// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CP/M machines' disks: each format there and back through the flux model, the directory's test, and a program put
// on a disk of its own.

#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> numbered(std::size_t size) {
  std::vector<std::uint8_t> bytes(size);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = static_cast<std::uint8_t>(i * 7 + i / 251);
  }
  return bytes;
}

} // namespace

TEST_CASE("CP/M disks: every format goes to flux and back", "[cpm-disk]") {
  for (const auto& format : cpm_disk_formats()) {
    INFO(format.id);
    const auto image = numbered(format.image_bytes());
    const auto disk = flux_from_cpm_sectors(image, format);
    CHECK(disk.cylinders() == format.cylinders);
    CHECK(disk.sides() == format.sides);
    const auto back = cpm_sectors_from_flux(disk, format);
    REQUIRE(back.has_value());
    CHECK(*back == image);
    const auto saved = write_cpm_disk(disk, "a disk.img", format.machines, "img");
    REQUIRE(saved.has_value());
    CHECK(saved->image == image);
    CHECK_FALSE(saved->converted);
  }
}

TEST_CASE("CP/M disks: their sizes", "[cpm-disk]") {
  CHECK(cpm_disk_format("osborne-sd").image_bytes() == 102400);
  CHECK(cpm_disk_format("osborne-dd").image_bytes() == 204800);
  CHECK(cpm_disk_format("kaypro-2").image_bytes() == 204800);
  CHECK(cpm_disk_format("kaypro-4").image_bytes() == 409600);
  CHECK(cpm_disk_format("qx10").image_bytes() == 405504);
  CHECK(cpm_disk_format("qx16").image_bytes() == 818176);
  CHECK(cpm_disk_format("tiki-90k").image_bytes() == 92160);
  CHECK(cpm_disk_format("tiki-200k").image_bytes() == 204800);
  CHECK(cpm_disk_format("tiki-400k").image_bytes() == 409600);
  CHECK(cpm_disk_format("osborne-vixen").image_bytes() == 409600);
  CHECK(cpm_disk_format("zorba").image_bytes() == 409600);
  CHECK(cpm_disk_format("tiki-800k").image_bytes() == 819200);
  CHECK(cpm_disk_format("rm380z-sd").image_bytes() == 81920);
  CHECK(cpm_disk_format("alphatronic").image_bytes() == 327680);
  CHECK(cpm_disk_format("iq151").image_bytes() == 256256);
  CHECK(cpm_disk_format("robotron-800").image_bytes() == 819200);
  CHECK(cpm_disk_format("juku").image_bytes() == 819200);
  CHECK(cpm_disk_format("profi").image_bytes() == 819200);
}

TEST_CASE("CP/M disks: the Juku's files have side 0 before side 1", "[cpm-disk]") {
  constexpr std::size_t kTrack = 10 * 512;
  const auto& format = cpm_disk_format("juku");
  const auto order = cpm_sector_order(format);
  CHECK(cpm_sector_place(format, order, 0) == 4 * kTrack);           // cylinder 2, side 0, after two reserved tracks
  CHECK(cpm_sector_place(format, order, 1) == 4 * kTrack + 2 * 512); // files skip every other sector
  CHECK(cpm_sector_place(format, order, 77 * 10) == 158 * kTrack);   // the last of side 0
  CHECK(cpm_sector_place(format, order, 78 * 10) == kTrack);         // the first of side 1
}

TEST_CASE("CP/M disks: a program on a disk of its own", "[cpm-disk]") {
  for (const auto& format : cpm_disk_formats()) {
    INFO(format.id);
    const auto program = numbered(40'000); // more than one directory entry holds
    const auto disk = cpm_disk_with_file(format, "folder/My Game (1983).com", program);
    const auto found = read_cpm_disk(disk);
    REQUIRE(found.has_value());
    // the same disk, sector for sector, has more than one maker: the first in the table is found
    const std::string_view first = format.id == "xerox-820"    ? "tiki-90k"
                                   : format.id == "ibm-3740"   ? "iq151"
                                   : format.id == "ampro-200k" ? "tiki-200k"
                                   : format.id == "v1050-ds"   ? "tiki-800k"
                                                               : format.id;
    CHECK(found->format->id == first);
    const std::string name(found->data.begin() + 1, found->data.begin() + 12);
    CHECK(name == "MYGAME  COM");
    const auto start = static_cast<std::ptrdiff_t>(format.directory_blocks * format.block);
    CHECK(std::equal(program.begin(), program.end(), found->data.begin() + start));
  }
}

TEST_CASE("CP/M disks: an image that ends early", "[cpm-disk]") {
  const auto& format = cpm_disk_format("kaypro-2");
  const auto program = numbered(5'000);
  const auto image = cpm_sectors_from_flux(cpm_disk_with_file(format, "A.COM", program), format);
  REQUIRE(image.has_value());
  const std::vector<std::uint8_t> cut(image->begin(), image->begin() + 61'440);
  CHECK(identify_cpm_sectors(cut, "kaypro") == &format);
  CHECK(identify_cpm_sectors(cut, "qx10") == nullptr);
  CHECK(identify_cpm_sectors(cut, "osborne qx10") == nullptr);
  CHECK(identify_cpm_sectors(cut, "osborne kaypro qx10") == &format);
  CHECK(identify_cpm_sectors(cut, "kay") == nullptr);
  const auto disk = load_cpm_disk(cut, "a.cpm", "kaypro", "kaypro-2");
  CHECK(cpm_sectors_from_flux(disk, format) == image);
}

TEST_CASE("CP/M disks: what isn't one", "[cpm-disk]") {
  const auto noise = numbered(204'800);
  CHECK(identify_cpm_sectors(noise) == nullptr);
  CHECK_FALSE(read_cpm_disk(flux_from_cpm_sectors(noise, cpm_disk_format("osborne-dd"))).has_value());
  CHECK_THROWS_AS(cpm_disk_with_file(cpm_disk_format("osborne-sd"), "BIG.COM", numbered(150'000)), DiskFormatError);
  // 46 blocks of 2K, less the directory's
  const auto room = cpm_file_room(cpm_disk_format("osborne-sd"));
  CHECK(room == 92'160);
  CHECK_NOTHROW(cpm_disk_with_file(cpm_disk_format("osborne-sd"), "FULL.COM", numbered(room)));
  CHECK_THROWS_AS(cpm_disk_with_file(cpm_disk_format("osborne-sd"), "OVER.COM", numbered(room + 1)), DiskFormatError);
}
