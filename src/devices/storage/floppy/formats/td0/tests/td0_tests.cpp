// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {

TEST_CASE("TD0: repeated data cannot unpack past its sector size", "[td0][malformed]") {
  std::vector<std::uint8_t> image(12 + 4 + 6 + 9, 0);
  image[0] = 'T';
  image[1] = 'D';
  image[2] = 0;

  std::uint16_t crc = 0;
  for (std::size_t i = 0; i < 10; ++i) {
    crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(image[i] << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0xA097 : crc << 1);
    }
  }
  image[10] = static_cast<std::uint8_t>(crc);
  image[11] = static_cast<std::uint8_t>(crc >> 8);

  std::size_t at = 12;
  image[at] = 1;
  image[at + 1] = 0;
  image[at + 2] = 0;
  image[at + 3] = 0;
  at += 4;
  image[at] = 0;
  image[at + 1] = 0;
  image[at + 2] = 1;
  image[at + 3] = 2;
  at += 6;
  image[at] = 7;
  image[at + 1] = 0;
  image[at + 2] = 1;
  image[at + 3] = 0xFF;
  image[at + 4] = 0xFF;
  image[at + 5] = 0;
  image[at + 6] = 0;
  image[at + 7] = 0xFF;
  image[at + 8] = 0xFF;

  CHECK_THROWS_AS(flux_from_td0(image), DiskFormatError);
}

} // namespace vitrine::devices
