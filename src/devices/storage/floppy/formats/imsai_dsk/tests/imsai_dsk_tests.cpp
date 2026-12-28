// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/imsai_dsk/imsai_dsk.h"
#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace vitrine::devices {

TEST_CASE("IMSAI DSK has 77 tracks of 26 128-byte sectors", "[floppy][imsai_dsk]") {
  std::vector<std::uint8_t> image(kImsaiDiskSize);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 29u + i / 128u) & 0xFFu);
  }
  HardSectorDisk disk = read_imsai_dsk(image);
  CHECK(disk.layout().cylinders == 77);
  CHECK(disk.layout().sides == 1);
  CHECK(disk.layout().sectors == 26);
  CHECK(disk.layout().sector_bytes == 128);
  CHECK(disk.track_bits() == 26 * 128 * 8);
  CHECK(disk.sector(0, 0, 0)[0] == image[0]);
  CHECK(disk.sector(76, 0, 25).back() == image.back());
  CHECK(write_imsai_dsk(disk) == image);
}

TEST_CASE("IMSAI DSK sectors stay in their disk order", "[floppy][imsai_dsk]") {
  std::vector<std::uint8_t> image(kImsaiDiskSize);
  const std::size_t first = 3 * 26 * 128;
  const std::size_t last = 76 * 26 * 128 + 25 * 128;
  image[first] = 0xA5;
  image[last + 127] = 0x5A;
  HardSectorDisk disk = read_imsai_dsk(image);
  CHECK(disk.sector(3, 0, 0)[0] == 0xA5);
  CHECK(disk.sector(76, 0, 25)[127] == 0x5A);
}

TEST_CASE("IMSAI DSK wrong sizes are refused", "[floppy][imsai_dsk]") {
  CHECK(kImsaiDiskSize == 256256);
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(kImsaiDiskSize - 1)), DiskFormatError);
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(kImsaiDiskSize + 128)), DiskFormatError);
}

} // namespace vitrine::devices
