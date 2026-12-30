// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flex_dsk/flex_dsk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <tuple>
#include <vector>

namespace {

std::vector<std::uint8_t> flex_image(int cylinders, int sides, int sectors) {
  std::vector<std::uint8_t> image(static_cast<std::size_t>(cylinders * sides * sectors * 256));
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 3u + i / 256u) & 0xFFu);
  }
  image[0x226] = static_cast<std::uint8_t>(cylinders - 1);
  image[0x227] = static_cast<std::uint8_t>(sectors * sides);
  return image;
}

} // namespace

namespace vitrine::devices {

TEST_CASE("FLEX geometry variants are read from the information sector", "[floppy][flexdsk]") {
  for (const auto [cylinders, sides, sectors] :
       {std::tuple{77, 1, 15}, std::tuple{77, 2, 15}, std::tuple{35, 1, 10}, std::tuple{40, 2, 10}}) {
    const auto image = flex_image(cylinders, sides, sectors);
    REQUIRE(is_flex_disk(image));
    const auto geometry = flex_geometry(image);
    REQUIRE(geometry);
    CHECK(geometry->cylinders == cylinders);
    CHECK(geometry->sides == sides);
    CHECK(geometry->sectors == sectors);
    CHECK(geometry->sector_size == 256);
  }
}

TEST_CASE("FLEX sectors and a 6800 boot sector round-trip", "[floppy][flexdsk]") {
  auto image = flex_image(35, 1, 10);
  image[0] = 0x8E;
  image[3] = 0x20;
  REQUIRE(is_flex_disk(image));
  const auto disk = flux_from_flex(image);
  CHECK(disk.cylinders() == 35);
  CHECK(disk.sides() == 1);
  CHECK(flex_from_flux(disk) == image);
  const auto back = flex_from_flux(disk);
  CHECK(back.front() == 0x8E);
  CHECK(back[3] == 0x20);
  CHECK(back.back() == image.back());
}

TEST_CASE("Poly CP/M 512-byte sectors are recognised", "[floppy][flexdsk]") {
  std::vector<std::uint8_t> image(77 * 2 * 8 * 512);
  image[0] = 0x86;
  image[1] = 0xC3;
  image[2] = 0xB7;
  image[3] = 0x00;
  REQUIRE(is_flex_disk(image));
  const auto geometry = flex_geometry(image);
  REQUIRE(geometry);
  CHECK(geometry->cylinders == 77);
  CHECK(geometry->sides == 2);
  CHECK(geometry->sectors == 8);
  CHECK(geometry->sector_size == 512);
}

TEST_CASE("FLEX damaged input is refused safely", "[floppy][flexdsk]") {
  CHECK_FALSE(is_flex_disk(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_flex_disk(std::vector<std::uint8_t>(295680)));
  CHECK_THROWS_AS(flux_from_flex(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(flux_from_flex(std::vector<std::uint8_t>(1000)), DiskFormatError);

  auto cut = flex_image(35, 1, 10);
  cut.resize(100);
  CHECK_THROWS_AS(flux_from_flex(cut), DiskFormatError);
}

} // namespace vitrine::devices
