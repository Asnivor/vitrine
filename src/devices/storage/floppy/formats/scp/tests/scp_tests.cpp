// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {

TEST_CASE("SCP: an enormous revolution count does not reserve the file", "[scp][malformed]") {
  std::vector<std::uint8_t> image(44, 0);
  image[0] = 'S';
  image[1] = 'C';
  image[2] = 'P';
  image[0x05] = 1;
  image[0x06] = 0;
  image[0x07] = 0;
  image[0x10] = 16;
  image[16] = 'T';
  image[17] = 'R';
  image[18] = 'K';
  // Triplet: index time, a 0xffffffff flux count, and a zero data offset.
  for (std::size_t i = 20; i + 12 <= image.size(); i += 12) {
    image[i + 4] = 0xFF;
    image[i + 5] = 0xFF;
    image[i + 6] = 0xFF;
    image[i + 7] = 0xFF;
  }
  CHECK_NOTHROW(flux_from_scp(image));
}

} // namespace vitrine::devices
