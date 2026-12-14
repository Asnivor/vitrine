// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Exidy Sorcerer's 332,640-byte Micropolis disk images: detection, conversion to the shared flux model and
// back, and the record checksum CP/M and the boot ROM use.

#include "devices/storage/floppy/formats/sorcerer/sorcerer_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> synthetic_image() {
  std::vector<std::uint8_t> image(static_cast<std::size_t>(77) * 16 * 270, 0);
  for (int track = 0; track < 77; ++track) {
    for (int sector = 0; sector < 16; ++sector) {
      std::vector<std::uint8_t> data(256);
      for (int i = 0; i < 256; ++i) {
        data[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((track * 31 + sector * 17 + i) & 0xFF);
      }
      const auto record = sorcerer_sector_record(track, sector, data);
      const auto at = (static_cast<std::size_t>(track) * 16 + static_cast<std::size_t>(sector)) * 270;
      std::copy(record.begin(), record.end(), image.begin() + static_cast<std::ptrdiff_t>(at));
    }
  }
  return image;
}

} // namespace

TEST_CASE("the Sorcerer disk layout is recognised by its records", "[sorcerer-format]") {
  auto image = synthetic_image();
  REQUIRE(is_sorcerer_disk(image));
  REQUIRE_FALSE(is_sorcerer_disk(std::span<const std::uint8_t>(image).first(image.size() - 1)));
  image[270 * 3 + 1] ^= 0x01;  // a wrong track number in a record's header
  REQUIRE_FALSE(is_sorcerer_disk(image));
}

TEST_CASE("a Sorcerer disk round-trips through the shared FM disk model", "[sorcerer-format]") {
  const auto image = synthetic_image();
  const FluxDisk disk = flux_from_sorcerer_disk(image);
  REQUIRE(disk.cylinders() == 77);
  REQUIRE(disk.sides() == 1);
  const auto back = sorcerer_disk_from_flux(disk);
  REQUIRE(back == image);
}

TEST_CASE("the Sorcerer record checksum adds the bytes with carry", "[sorcerer-format]") {
  std::vector<std::uint8_t> record(270, 0);
  record[0] = 0xFF;
  record[1] = 0x12;
  record[2] = 0x34;
  record[13] = 0xF0;
  record[14] = 0x20;
  record[269] = sorcerer_sector_checksum(record);
  // 0x12 + 0x34 = 0x46; + 0xF0 = 0x136 (carry 1, low byte 0x36); + 0x20 + 1 = 0x57.
  REQUIRE(record[269] == 0x57);
}
