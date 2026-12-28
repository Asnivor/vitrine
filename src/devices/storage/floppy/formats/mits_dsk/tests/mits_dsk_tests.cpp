// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/controllers/mits_dcdd/mits_dcdd.h"
#include "devices/storage/floppy/formats/mits_dsk/mits_dsk.h"
#include "devices/storage/floppy/media/hard_sector_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

constexpr std::size_t kTrackSize =
    static_cast<std::size_t>(vitrine::devices::MitsDcdd::kSectors) * vitrine::devices::MitsDcdd::kSectorBytes;

} // namespace

namespace vitrine::devices {

TEST_CASE("MITS DSK sizes and first two track signatures", "[floppy][mits_dsk]") {
  std::vector<std::uint8_t> image(MitsDcdd::kTracks * kTrackSize);
  image[0] = 0x80;
  image[kTrackSize] = 0x81;
  CHECK(is_mits_disk_size(image.size()));
  CHECK(is_mits_disk(image));
  CHECK(is_mits_disk_size(337664));
  CHECK_FALSE(is_mits_disk(std::vector<std::uint8_t>(image.size())));
}

TEST_CASE("MITS DSK sectors read and write back", "[floppy][mits_dsk]") {
  std::vector<std::uint8_t> image(MitsDcdd::kTracks * kTrackSize);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 5u + i / 137u) & 0xFFu);
  }
  HardSectorDisk disk = read_mits_dsk(image);
  CHECK(disk.layout().cylinders == 77);
  CHECK(disk.layout().sides == 1);
  CHECK(disk.layout().sectors == 32);
  CHECK(disk.layout().sector_bytes == 137);
  CHECK(disk.track_bits() == 32 * 137 * 8);
  CHECK(disk.sector(0, 0, 0)[0] == image[0]);
  CHECK(disk.sector(76, 0, 31).back() == image.back());
  CHECK(write_mits_dsk(disk) == image);
}

TEST_CASE("MITS DSK longer image loses only its extra tail", "[floppy][mits_dsk]") {
  std::vector<std::uint8_t> image(337664);
  for (std::size_t i = 0; i < 337568; ++i) {
    image[i] = static_cast<std::uint8_t>(i & 0xFFu);
  }
  CHECK(is_mits_disk_size(image.size()));
  HardSectorDisk disk = read_mits_dsk(image);
  CHECK(disk.bytes().size() == 337568);
  CHECK(write_mits_dsk(disk).size() == 337568);
  CHECK(write_mits_dsk(disk).back() == static_cast<std::uint8_t>((337567u) & 0xFFu));
}

TEST_CASE("MITS DSK wrong sizes are refused", "[floppy][mits_dsk]") {
  CHECK_FALSE(is_mits_disk_size(1000));
  CHECK_THROWS_AS(read_mits_dsk(std::vector<std::uint8_t>{}), DiskFormatError);
  CHECK_THROWS_AS(read_mits_dsk(std::vector<std::uint8_t>(337567)), DiskFormatError);
  CHECK_THROWS_AS(read_mits_dsk(std::vector<std::uint8_t>(337665)), DiskFormatError);
}

namespace vitrine::devices {

TEST_CASE("MITS DSK every short first prefix is safely refused", "[floppy][mits_dsk][damage]") {
  std::vector<std::uint8_t> image(MitsDcdd::kTracks * kTrackSize);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>((i * 5u + i / 137u) & 0xFFu);
  }
  for (std::size_t length = 0; length <= 300; ++length) {
    CAPTURE(length);
    try {
      const HardSectorDisk disk = read_mits_dsk(std::span(image.data(), length));
      CHECK(disk.layout().cylinders == 77);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("MITS DSK prefix threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("MITS DSK prefix threw an unknown exception");
    }
  }
}

TEST_CASE("MITS DSK cuts through first and second track headers stay bounded", "[floppy][mits_dsk][damage]") {
  const std::vector<std::uint8_t> image(337568, 0);
  for (const std::size_t length : {std::size_t{1}, std::size_t{136}, std::size_t{137}, std::size_t{kTrackSize - 1},
                                   std::size_t{kTrackSize}, std::size_t{kTrackSize + 1}, std::size_t{337568 - 1}}) {
    CAPTURE(length);
    try {
      const HardSectorDisk disk = read_mits_dsk(std::span(image.data(), length));
      CHECK(disk.layout().sectors == 32);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL("MITS DSK cut threw a non-format exception: " << error.what());
    } catch (...) {
      FAIL("MITS DSK cut threw an unknown exception");
    }
  }
}

TEST_CASE("MITS DSK empty zero and FF spans are refused or bounded", "[floppy][mits_dsk][damage]") {
  CHECK_FALSE(is_mits_disk(std::span<const std::uint8_t>{}));
  CHECK_THROWS_AS(read_mits_dsk(std::vector<std::uint8_t>{}), DiskFormatError);
  for (const std::uint8_t value : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    const std::vector<std::uint8_t> image(337568, value);
    CHECK(is_mits_disk_size(image.size()));
    CHECK_FALSE(is_mits_disk(image));
    const HardSectorDisk disk = read_mits_dsk(image);
    CHECK(disk.layout().cylinders == 77);
    CHECK(disk.layout().sectors == 32);
  }
}

TEST_CASE("MITS DSK extreme and zero sizes are not accepted", "[floppy][mits_dsk][damage]") {
  for (const std::size_t size :
       {std::size_t{0}, std::size_t{1}, std::size_t{136}, std::size_t{137}, std::size_t{kTrackSize - 1},
        std::size_t{kTrackSize}, std::size_t{337567}, std::size_t{337568}, std::size_t{337664}, std::size_t{337665}}) {
    CAPTURE(size);
    const bool accepted = is_mits_disk_size(size);
    CHECK(accepted == (size == 337568 || size == 337664));
  }
}

TEST_CASE("MITS DSK the longer tail contains no requested extra sector", "[floppy][mits_dsk][damage]") {
  std::vector<std::uint8_t> image(337664, 0xFF);
  CHECK(is_mits_disk_size(image.size()));
  const HardSectorDisk disk = read_mits_dsk(image);
  CHECK(disk.bytes().size() == 337568);
  CHECK(write_mits_dsk(disk).size() == 337568);
  CHECK(write_mits_dsk(disk).back() == 0xFF);
}

} // namespace vitrine::devices

} // namespace vitrine::devices
