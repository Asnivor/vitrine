// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CP/M machines' disks: each format there and back through the flux model, the directory's test, and a program put
// on a disk of its own.

#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <span>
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

TEST_CASE("CP/M disks: the Zorba's second side has its own sector numbers", "[cpm-disk]") {
  const auto& format = cpm_disk_format("zorba");
  const auto order = cpm_sector_order(format);
  CHECK(format.second_side_first == 11);
  CHECK(format.second_side_head_0);

  // Each side has 10 sectors. Two reserved tracks put the data start at 10 KiB.
  // Logical sector 10 is track 1, and sector 20 is track 2.
  const std::size_t side_track = 5120;
  CHECK(cpm_sector_place(format, order, 10) == 3 * side_track);
  CHECK(cpm_sector_place(format, order, 20) == 4 * side_track);
}

TEST_CASE("CP/M disks: QX boot sectors keep their separate byte counts", "[cpm-disk]") {
  const auto& qx10 = cpm_disk_format("qx10");
  const auto& qx16 = cpm_disk_format("qx16");

  // QX-10 has 2 boot cylinders by 2 sides, with 16 sectors of 256 bytes.
  CHECK(qx10.boot_bytes() == 16'384);
  CHECK(cpm_data_start(qx10) == 16'384);
  // QX-16 has one boot track of 16 sectors of 256 bytes. The 4 reserved
  // tracks leave 3 ordinary 5 KiB tracks between boot and the data area.
  CHECK(qx16.boot_bytes() == 4'096);
  CHECK(cpm_data_start(qx16) == 19'456);
}

TEST_CASE("CP/M disks: z88dk's QX-10 directory has 64 entries", "[cpm-disk]") {
  const auto& epson = cpm_disk_format("qx10");
  const auto& z88dk = cpm_disk_format("qx10-z88dk");
  CHECK(epson.entries == 128);
  CHECK(z88dk.entries == 64);
  CHECK(z88dk.directory_blocks == 1);

  const auto program = numbered(40'000);
  const auto disk = cpm_disk_with_file(z88dk, "GAME.COM", program);
  const auto found = read_cpm_disk(disk);
  REQUIRE(found.has_value());
  CHECK(found->format->id == "qx10-z88dk");

  const auto image = cpm_sectors_from_flux(disk, z88dk);
  REQUIRE(image.has_value());
  CHECK(identify_cpm_sectors(*image, "qx10") == &z88dk);
}

TEST_CASE("CP/M disks: load COM puts the program in Kaypro data blocks", "[cpm-disk]") {
  const auto program = numbered(1'500);
  const auto disk = load_cpm_disk(program, "TEST.COM", "kaypro", "kaypro-2");
  const auto image = cpm_sectors_from_flux(disk, cpm_disk_format("kaypro-2"));
  REQUIRE(image.has_value());

  const auto found = read_cpm_disk(disk);
  REQUIRE(found.has_value());
  CHECK(found->format->id == "kaypro-2");
  const std::string name(found->data.begin() + 1, found->data.begin() + 12);
  CHECK(name == "TEST    COM");

  // Kaypro 2 keeps four 1 KiB directory blocks. The program starts at byte
  // 4096 in the logical data area and the rest is 0x1A to the record boundary.
  CHECK(found->data[4096] == program[0]);
  CHECK(found->data[4096 + 1'499] == program[1'499]);
  CHECK(found->data[4096 + 1'500] == 0x1A);
}

TEST_CASE("CP/M every short prefix gives padded sectors or a format error", "[cpm-disk][damage]") {
  const auto& format = cpm_disk_format("kaypro-2");
  const auto whole = numbered(format.image_bytes());
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span(whole).first(length);
    try {
      const FluxDisk disk = flux_from_cpm_sectors(cut, format);
      CHECK(disk.cylinders() == format.cylinders);
      CHECK(disk.sides() == format.sides);
    } catch (const DiskFormatError&) {
    } catch (...) {
      FAIL("CP/M short data raised an exception other than DiskFormatError");
    }
  }

  const auto cut = std::span(whole).first(61'440);
  CHECK_NOTHROW(flux_from_cpm_sectors(cut, format));
}

TEST_CASE("CP/M empty, uniform zero and uniform FF images", "[cpm-disk][damage]") {
  CHECK(identify_cpm_sectors(std::vector<std::uint8_t>{}) == nullptr);
  CHECK_FALSE(
      read_cpm_disk(flux_from_cpm_sectors(std::vector<std::uint8_t>{}, cpm_disk_format("kaypro-2"))).has_value());

  for (const std::uint8_t fill : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    const auto& format = cpm_disk_format("kaypro-2");
    const std::vector<std::uint8_t> uniform(format.image_bytes(), fill);
    CHECK(identify_cpm_sectors(uniform) == nullptr);
    CHECK_NOTHROW(flux_from_cpm_sectors(uniform, format));
  }
}

TEST_CASE("CP/M zero skew does not advance the sector permutation", "[cpm-disk][damage]") {
  CpmDiskFormat format = cpm_disk_format("kaypro-2");
  format.sectors = 10;
  format.skew = 0;
  const auto order = cpm_sector_order(format);
  CHECK(order.size() == 10);
}
