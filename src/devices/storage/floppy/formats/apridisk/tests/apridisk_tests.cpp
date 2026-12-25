// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apridisk/apridisk.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint32_t kSector = 0xE31D0001;
constexpr std::uint32_t kComment = 0xE31D0002;
constexpr int kStored = 0x9E90;
constexpr int kRepeated = 0x3E5A;

void put(std::vector<std::uint8_t>& file, std::uint32_t value, int bytes) {
  for (int index = 0; index < bytes; ++index) {
    file.push_back(static_cast<std::uint8_t>(value >> (8 * index)));
  }
}

void add_item(std::vector<std::uint8_t>& file, std::uint32_t kind, int storage, const std::vector<std::uint8_t>& data,
              int cylinder = 0, int head = 0, int sector = 0) {
  constexpr int kHeader = 18; // two spare bytes, as Apridisk writes it
  put(file, kind, 4);
  put(file, static_cast<std::uint32_t>(storage), 2);
  put(file, kHeader, 2);
  put(file, static_cast<std::uint32_t>(data.size()), 4);
  put(file, static_cast<std::uint32_t>(head), 1);
  put(file, static_cast<std::uint32_t>(sector), 1);
  put(file, static_cast<std::uint32_t>(cylinder), 2);
  put(file, 0, 2);
  file.insert(file.end(), data.begin(), data.end());
}

std::vector<std::uint8_t> make_image() {
  constexpr std::string_view kSignature = "ACT Apricot disk image\x1A\x04";
  std::vector<std::uint8_t> file(kSignature.begin(), kSignature.end());
  file.resize(128);
  add_item(file, kComment, kStored, {'D', 'i', 's', 'k', 0});
  for (int cylinder = 0; cylinder < 70; ++cylinder) {
    for (int sector = 1; sector <= 9; ++sector) {
      if (sector == 5) {
        add_item(file, kSector, kRepeated, {0x00, 0x02, 0xE5}, cylinder, 0, sector);
      } else {
        add_item(file, kSector, kStored, std::vector<std::uint8_t>(512, static_cast<std::uint8_t>(cylinder + sector)),
                 cylinder, 0, sector);
      }
    }
  }
  return file;
}

} // namespace

TEST_CASE("Apridisk: the sectors, whole and repeated, in their places", "[devices][floppy][apridisk]") {
  const auto file = make_image();
  REQUIRE(is_apridisk(file));
  const ApridiskImage image = parse_apridisk(file);
  CHECK(image.comment == "Disk");
  CHECK(image.geometry.cylinders == 70);
  CHECK(image.geometry.heads == 1);
  CHECK(image.geometry.sectors_per_track == 9);
  REQUIRE(image.sectors.size() == std::size_t{70} * 9 * 512);
  CHECK(image.sectors[0] == 1);
  CHECK(image.sectors[4 * 512] == 0xE5);
  CHECK(image.sectors[(std::size_t{69} * 9 + 8) * 512 + 511] == 78);
}

TEST_CASE("Apridisk: a PC's drive takes it, and gives the sectors back", "[devices][floppy][apridisk]") {
  const auto file = make_image();
  const PcDisk disk = load_pc_disk(file);
  REQUIRE(disk.geometry.has_value());
  CHECK(pc_sectors_from_flux(disk.disk, *disk.geometry) == parse_apridisk(file).sectors);
  // And a plain image of that size is the same disk.
  const PcDisk plain = load_pc_disk(parse_apridisk(file).sectors);
  REQUIRE(plain.geometry.has_value());
  CHECK(plain.geometry->cylinders == 70);
  CHECK(plain.geometry->heads == 1);
}

TEST_CASE("Apridisk: a file cut short is refused", "[devices][floppy][apridisk]") {
  auto file = make_image();
  file.resize(file.size() - 100);
  CHECK_THROWS_AS(parse_apridisk(file), DiskFormatError);
  file.resize(128);
  CHECK_THROWS_AS(parse_apridisk(file), DiskFormatError);
}
