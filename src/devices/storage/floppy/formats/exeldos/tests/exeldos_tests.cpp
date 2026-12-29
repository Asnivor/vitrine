// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string_view>

using namespace vitrine::devices;

namespace {

void put(std::vector<std::uint8_t>& disk, std::size_t at, std::string_view text) {
  std::ranges::transform(text, disk.begin() + static_cast<std::ptrdiff_t>(at),
                         [](char c) { return static_cast<std::uint8_t>(c); });
}

// A disk with INIT.SYS in two pieces, units 5 and 9, its descriptor in unit 4, and a second part of the catalogue in
// unit 3 with a file whose descriptor is off the disk.
std::vector<std::uint8_t> disk() {
  std::vector<std::uint8_t> d(ExelDos::kSide);
  put(d, 0, std::string_view("\xA5\x5A\x55\xAA\x00\xFF", 6));
  d[16] = 0x3F;
  put(d, 512, std::string_view("\xD0\x0D" "INIT         SYS\x00\x04", 20));
  d[512 + 511] = 3;
  put(d, 3 * 512, std::string_view("\xD0\x0D" "LOST            \x7F\xFF", 20));
  put(d, 4 * 512, std::string_view("\xFD\x01\x00\x02\x01\x00", 6));
  put(d, 4 * 512 + 13, std::string_view("\x00\x05\x01\x00\x09\x01", 6));
  d[5 * 512] = 0x11;
  d[9 * 512] = 0x22;
  return d;
}

} // namespace

TEST_CASE("An ExelDOS disk's catalogue and files are read", "[exeldos]") {
  auto d = disk();
  REQUIRE(is_exeldos_disk(d, d.size()));
  CHECK(exeldos_sectors(d) == d);
  const auto files = exeldos_files(d);
  REQUIRE(files.size() == 2);
  CHECK((files[0].name == "INIT" && files[0].extension == "SYS"));
  CHECK(files[0].write_protected);
  CHECK_FALSE(files[0].relative);
  CHECK((files[0].records == 2 && files[0].record_length == 256));
  CHECK(files[0].units() == 2);
  const auto bytes = exeldos_read(d, files[0]);
  REQUIRE(bytes.size() == 1024);
  CHECK((bytes[0] == 0x11 && bytes[512] == 0x22));
  CHECK((files[1].name == "LOST" && files[1].extension.empty() && files[1].pieces.empty()));
  CHECK((exeldos_unit_taken(d, 5) && !exeldos_unit_taken(d, 6)));
}

TEST_CASE("An ExelDOS catalogue that loops or is damaged ends", "[exeldos]") {
  auto d = disk();
  d[3 * 512 + 511] = 1; // back to the start
  CHECK(exeldos_files(d).size() == 2);
  d[3 * 512] = 0;
  CHECK(exeldos_files(d).size() == 1);
  d[4 * 512 + 14] = 0xFF; // a piece that begins past the end
  d[4 * 512 + 13] = 0xFF;
  CHECK(exeldos_files(d)[0].pieces.empty());
  d[0] = 0;
  CHECK_FALSE(is_exeldos_disk(d, d.size()));
  CHECK(exeldos_sectors(d).empty());
}

TEST_CASE("An ExelDOS disk is read from a dump of its tracks", "[exeldos]") {
  const auto d = disk();
  const auto dump = d88_from_flux(flux_from_raw_sectors(d, exeldos_geometry(1)));
  CHECK(exeldos_sectors(dump) == d);
}
