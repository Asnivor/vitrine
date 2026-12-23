// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/thomson/sap.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <stdexcept>
#include <string_view>

using namespace vitrine::devices;

TEST_CASE("A SAP archive gives its sectors by their numbers, and says which are damaged", "[devices][floppy][thomson]") {
  constexpr std::string_view kSignature = "SYSTEME D'ARCHIVAGE PUKALL S.A.P. (c) Alexandre PUKALL Avril 1998";
  std::vector<std::uint8_t> image(kSapHeader);
  image[0] = 3; // 40 tracks, 256 bytes a sector
  std::ranges::copy(kSignature, image.begin() + 1);
  for (int track = 0; track < 40; ++track) {
    for (int n = 0; n < 16; ++n) {
      const auto number = static_cast<std::uint8_t>(16 - n); // the wrong way round
      const std::uint8_t id[] = {0, 0, static_cast<std::uint8_t>(track), number};
      std::uint16_t crc = 0xFFFF;
      for (const auto b : id) {
        crc = sap_checksum(crc, b);
        image.push_back(b);
      }
      for (int i = 0; i < 256; ++i) {
        const auto value = static_cast<std::uint8_t>(track * 16 + number);
        crc = sap_checksum(crc, value);
        image.push_back(value ^ kSapMask);
      }
      image.push_back(static_cast<std::uint8_t>(crc >> 8));
      image.push_back(static_cast<std::uint8_t>(crc));
    }
  }
  REQUIRE(is_sap(image));
  auto disk = read_sap(image);
  CHECK(disk.bytes.size() == 40 * 16 * 256);
  CHECK(disk.bad.empty());
  CHECK(disk.bytes[(3 * 16 + 4) * 256] == 3 * 16 + 5);
  image[kSapHeader + 4 + 10] ^= 1; // in the first record, sector 16's
  disk = read_sap(image);
  REQUIRE(disk.bad.size() == 1);
  CHECK(disk.bad[0] == 15 * 256);
  image.pop_back();
  CHECK_THROWS_AS(read_sap(image), std::runtime_error);
}
