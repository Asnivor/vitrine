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

TEST_CASE("IMSAI DSK every first-byte cut is refused", "[floppy][imsai_dsk][damage]") {
  for (std::size_t length = 0; length <= 300; ++length) {
    CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(length)), DiskFormatError);
  }
}

TEST_CASE("IMSAI DSK cuts through sectors are refused", "[floppy][imsai_dsk][damage]") {
  for (const std::size_t length : {kImsaiDiskSize / 2, kImsaiDiskSize - 128, kImsaiDiskSize - 1}) {
    CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(length, 0)), DiskFormatError);
  }
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(128)), DiskFormatError);
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>(kImsaiDiskSize + 1)), DiskFormatError);
}

TEST_CASE("IMSAI DSK every FF byte and every zero byte are usable", "[floppy][imsai_dsk][damage]") {
  const std::vector<std::uint8_t> all_ff(kImsaiDiskSize, 0xFF);
  const std::vector<std::uint8_t> all_zero(kImsaiDiskSize, 0);

  const auto ff_disk = read_imsai_dsk(all_ff);
  CHECK(ff_disk.sector(0, 0, 0).front() == 0xFF);
  CHECK(ff_disk.sector(76, 0, 25).back() == 0xFF);

  const auto zero_disk = read_imsai_dsk(all_zero);
  CHECK(zero_disk.sector(0, 0, 0).front() == 0);
  CHECK(zero_disk.sector(76, 0, 25).back() == 0);
}

TEST_CASE("IMSAI DSK an empty image is refused", "[floppy][imsai_dsk][damage]") {
  CHECK_THROWS_AS(read_imsai_dsk(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK(write_imsai_dsk(read_imsai_dsk(std::vector<std::uint8_t>(kImsaiDiskSize, 0))).size() == kImsaiDiskSize);
}

} // namespace vitrine::devices
