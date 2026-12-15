// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d88/d88.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("Sharp 2D sectors survive conversion to D88 and back", "[x1][d88]") {
  std::vector<std::uint8_t> raw(kSharp2DBytes);
  raw.front() = 1;
  raw[4096] = 2;
  raw.back() = 3;
  auto disk = flux_from_2d(raw);
  disk.write_protected = true;
  auto image = d88_from_flux(disk);
  REQUIRE(is_known_disk_image(image));
  const auto loaded = load_disk_image(image);
  CHECK(loaded.write_protected);
  CHECK(sharp_2d_from_flux(loaded) == raw);
  image[0x23] = 0xFF;
  CHECK_THROWS_AS(flux_from_d88(image), DiskFormatError);
  CHECK_THROWS_AS(flux_from_2d(image), DiskFormatError);
}
