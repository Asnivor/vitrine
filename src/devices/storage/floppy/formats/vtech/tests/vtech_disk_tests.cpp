// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/vtech/vtech_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::array<std::uint8_t, 8> kHeader = {0x80, 0x80, 0x80, 0x00, 0xFE, 0xE7, 0x18, 0xC3};
constexpr std::array<std::uint8_t, 8> kData = {0x80, 0x80, 0x80, 0x00, 0xC3, 0x18, 0xE7, 0xFE};

std::vector<std::uint8_t> one_sector(int track, int sector) {
  std::vector<std::uint8_t> image(kHeader.begin(), kHeader.end());
  image.push_back(static_cast<std::uint8_t>(track));
  image.push_back(static_cast<std::uint8_t>(sector));
  image.push_back(static_cast<std::uint8_t>((track + sector) & 0xff));
  image.insert(image.end(), kData.begin(), kData.end());
  for (int i = 0; i < kVtechSectorBytes; ++i) {
    image.push_back(static_cast<std::uint8_t>(track * 31 + sector * 7 + i));
  }
  image.push_back(0);
  image.push_back(0);
  return image;
}

} // namespace

TEST_CASE("VTech disks: marks, track numbers, sectors and 128-byte data", "[vtech][floppy]") {
  auto image = one_sector(3, 4);
  const auto next = one_sector(39, 15);
  image.insert(image.end(), next.begin(), next.end());
  REQUIRE(is_vtech_disk(image));
  const auto sectors = read_vtech_disk(image);
  REQUIRE(sectors.size() == 2);
  CHECK(sectors[0].track == 3);
  CHECK(sectors[0].sector == 4);
  CHECK(sectors[0].data.size() == 128);
  CHECK(sectors[0].data.front() == static_cast<std::uint8_t>(3 * 31 + 4 * 7));
  CHECK(sectors[0].data.back() == static_cast<std::uint8_t>(93 + 28 + 127));
  CHECK(sectors[1].track == 39);
  CHECK(sectors[1].sector == 15);
  CHECK(sectors[1].data.back() == static_cast<std::uint8_t>(39 * 31 + 15 * 7 + 127));

  auto bad_check = one_sector(5, 6);
  bad_check[10] ^= 1; // the header checksum is track plus sector
  CHECK(read_vtech_disk(bad_check).empty());
  CHECK_FALSE(is_vtech_disk(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_vtech_disk(std::vector<std::uint8_t>{0x80, 0x80, 0x80, 0, 0xfe}));
}

TEST_CASE("VTech disks: damaged headers and cut-off data are refused safely", "[vtech][floppy]") {
  CHECK(read_vtech_disk(std::vector<std::uint8_t>(kHeader.begin(), kHeader.end())).empty());
  auto cut = one_sector(7, 8);
  cut.resize(cut.size() - 70);
  CHECK(read_vtech_disk(cut).empty());

  auto bad_track = one_sector(40, 1);
  CHECK(read_vtech_disk(bad_track).empty());
  auto bad_sector = one_sector(1, 16);
  CHECK(read_vtech_disk(bad_sector).empty());
}

} // namespace vitrine::devices
