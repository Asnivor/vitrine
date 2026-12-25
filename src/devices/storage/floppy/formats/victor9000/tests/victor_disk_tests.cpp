// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/victor9000/victor_disk.h"

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::GcrFormatError;
using vitrine::devices::VictorDisk;

namespace {

std::vector<std::uint8_t> sample_image(std::size_t bytes) {
  std::vector<std::uint8_t> image(bytes);
  for (std::size_t at = 0; at < image.size(); ++at) {
    image[at] = static_cast<std::uint8_t>(at * 7 + at / 512);
  }
  return image;
}

constexpr std::size_t kOneSide = 626'688;
constexpr std::size_t kTwoSides = 1'224'192;

} // namespace

TEST_CASE("Victor disk: the zones", "[victordisk]") {
  CHECK(VictorDisk::sectors_of(0, 0) == 19);
  CHECK(VictorDisk::sectors_of(0, 79) == 12);
  CHECK(VictorDisk::sectors_of(1, 0) == 18);
  CHECK(VictorDisk::sectors_of(1, 79) == 11);
  CHECK(VictorDisk::speed_of(0, 0) == 252);
  CHECK(VictorDisk::speed_of(0, 37) == 300);
  CHECK(VictorDisk::speed_of(1, 75) == 417);
}

TEST_CASE("Victor disk: sectors come back as they were", "[victordisk]") {
  for (const std::size_t bytes : {kOneSide, kTwoSides}) {
    const auto image = sample_image(bytes);
    const VictorDisk disk = VictorDisk::from_sectors(image);
    CHECK(disk.double_sided() == (bytes == kTwoSides));
    const VictorDisk::Sectors sectors = disk.sectors();
    CHECK(sectors.complete);
    CHECK(sectors.image == image);
  }
}

TEST_CASE("Victor disk: another size is refused", "[victordisk]") {
  CHECK_THROWS_AS(VictorDisk::from_sectors(sample_image(368'640)), GcrFormatError);
}

TEST_CASE("Victor disk: a state holds what was written", "[victordisk]") {
  VictorDisk disk = VictorDisk::from_sectors(sample_image(kOneSide));
  std::vector<std::byte> before;
  auto clean = vitrine::emu::StateArchive::writer(before);
  disk.sync_writes(clean);

  for (std::uint32_t at = 0; at < 20'000; ++at) {
    disk.write_bit(0, 5, at, true);
  }
  CHECK(disk.has_writes());
  CHECK_FALSE(disk.read_sector(0, 5, 0).has_value());
  std::vector<std::byte> after;
  auto written = vitrine::emu::StateArchive::writer(after);
  disk.sync_writes(written);

  auto back = vitrine::emu::StateArchive::reader(before);
  disk.sync_writes(back);
  CHECK_FALSE(disk.has_writes());
  CHECK(disk.read_sector(0, 5, 0).has_value());

  auto again = vitrine::emu::StateArchive::reader(after);
  disk.sync_writes(again);
  CHECK(disk.has_writes());
  CHECK_FALSE(disk.read_sector(0, 5, 0).has_value());
}
