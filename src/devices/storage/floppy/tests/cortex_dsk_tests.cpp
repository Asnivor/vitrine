// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/cortex_dsk/cortex_dsk.h"
#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;

std::vector<std::uint8_t> image_of(int cylinders, int sides, int density) {
  std::vector<std::uint8_t> image(static_cast<std::size_t>(cylinders * sides * 16 * 128 * density));
  for (std::size_t index = 0; index < image.size(); ++index) {
    image[index] = static_cast<std::uint8_t>(index * 7 + index / 256);
  }
  for (const char character : std::string_view("CORTEX DISK")) {
    image.push_back(static_cast<std::uint8_t>(character));
  }
  for (const int value : {0, cylinders, sides, density, 0}) {
    image.push_back(static_cast<std::uint8_t>(value));
  }
  return image;
}

} // namespace

TEST_CASE("Cortex disk images: both densities come back as they were", "[cortexdsk]") {
  for (const int density : {1, 2}) {
    for (const int sides : {1, 2}) {
      CAPTURE(density, sides);
      const auto image = image_of(40, sides, density);
      REQUIRE(devices::has_cortex_trailer(image));
      const auto disk = devices::flux_from_cortex(image);
      CHECK(disk.cylinders() == 40);
      CHECK(disk.sides() == sides);
      CHECK(devices::cortex_from_flux(disk) == image);
    }
  }
}

TEST_CASE("Cortex disk images: another size is refused", "[cortexdsk]") {
  CHECK_THROWS_AS(devices::flux_from_cortex(std::vector<std::uint8_t>(1000)), devices::DiskFormatError);
}
