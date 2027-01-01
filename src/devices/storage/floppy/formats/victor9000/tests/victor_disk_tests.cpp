// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/victor9000/victor_disk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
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

TEST_CASE("Victor disk: the image label and accepted sizes", "[victordisk]") {
  auto image = sample_image(kOneSide);
  image[26] = 0x00;
  image[27] = 0x02;
  CHECK(VictorDisk::is_image_size(kOneSide));
  CHECK(VictorDisk::is_image(image));

  image = sample_image(kTwoSides);
  image[26] = 0x00;
  image[27] = 0x02;
  CHECK(VictorDisk::is_image_size(kTwoSides));
  CHECK(VictorDisk::is_image(image));

  CHECK_FALSE(VictorDisk::is_image_size(kOneSide - 1));
  CHECK_FALSE(VictorDisk::is_image_size(kOneSide + VictorDisk::kSectorBytes));
}

TEST_CASE("Victor disk: sectors at side and track boundaries read exactly", "[victordisk]") {
  const auto image = sample_image(kTwoSides);
  const VictorDisk disk = VictorDisk::from_sectors(image);
  const auto first = disk.read_sector(0, 0, 0);
  REQUIRE(first.has_value());
  CHECK(first->size() == VictorDisk::kSectorBytes);
  CHECK(first->front() == 0);
  CHECK(first->back() == static_cast<std::uint8_t>((511 * 7 + 511 / 512) & 0xFF));

  const auto upper_first = disk.read_sector(1, 0, 0);
  REQUIRE(upper_first.has_value());
  // 626688 is divisible by 256, and 626688 / 512 = 1224 = 200 modulo 256.
  CHECK(upper_first->front() == 0xC8);
  const auto last_lower_sector = disk.read_sector(1, 79, 10);
  REQUIRE(last_lower_sector.has_value());
  CHECK(last_lower_sector->size() == VictorDisk::kSectorBytes);
}

TEST_CASE("Victor disk: out-of-range sectors are not readable", "[victordisk]") {
  const VictorDisk disk = VictorDisk::from_sectors(sample_image(kOneSide));
  CHECK_FALSE(disk.read_sector(0, 0, 19).has_value());
  CHECK_FALSE(disk.read_sector(0, 79, 12).has_value());
  CHECK_FALSE(disk.read_sector(1, 0, 0).has_value());
}

TEST_CASE("Victor disk: a saved write resumes like an unsaved second disk", "[victordisk]") {
  VictorDisk original = VictorDisk::from_sectors(sample_image(kOneSide));
  VictorDisk restored = VictorDisk::from_sectors(sample_image(kOneSide));

  for (std::uint32_t at = 0; at < 10'000; ++at) {
    original.write_bit(0, 5, at, (at & 1) != 0);
  }
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  original.sync_writes(writer);

  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.sync_writes(reader);

  for (std::uint32_t at = 10'000; at < 20'000; ++at) {
    const bool bit = (at & 1) != 0;
    original.write_bit(0, 5, at, bit);
    restored.write_bit(0, 5, at, bit);
  }

  const auto& original_track = original.track(0, 5);
  const auto& restored_track = restored.track(0, 5);
  CHECK(original_track.bit_count == restored_track.bit_count);
  CHECK(original_track.bits == restored_track.bits);
  CHECK(original.has_writes());
  CHECK(restored.has_writes());
  CHECK_FALSE(original.read_sector(0, 5, 0).has_value());
  CHECK_FALSE(restored.read_sector(0, 5, 0).has_value());
}

TEST_CASE("Victor disk: every short file prefix is refused", "[victordisk][damage]") {
  const auto image = sample_image(kOneSide);
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::span<const std::uint8_t> cut(image.data(), length);
    CHECK_FALSE(VictorDisk::is_image(cut));
    CHECK_THROWS_AS(VictorDisk::from_sectors(cut), GcrFormatError);
  }
}

TEST_CASE("Victor disk: zero, FF and maximum image sizes are refused", "[victordisk][damage]") {
  CHECK_FALSE(VictorDisk::is_image_size(0));
  CHECK_FALSE(VictorDisk::is_image_size(1));
  CHECK_FALSE(VictorDisk::is_image_size(std::numeric_limits<std::size_t>::max()));
  CHECK_FALSE(VictorDisk::is_image(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(VictorDisk::from_sectors(std::vector<std::uint8_t>{}), GcrFormatError);

  auto zeros = sample_image(kOneSide);
  std::ranges::fill(zeros, std::uint8_t{0});
  CHECK_FALSE(VictorDisk::is_image(zeros));
  auto ones = sample_image(kOneSide);
  std::ranges::fill(ones, std::uint8_t{0xFF});
  CHECK_FALSE(VictorDisk::is_image(ones));
}

TEST_CASE("Victor disk: the first and last valid sector numbers read exactly", "[victordisk][damage]") {
  const VictorDisk disk = VictorDisk::from_sectors(sample_image(kTwoSides));
  const auto first = disk.read_sector(0, 0, 0);
  REQUIRE(first.has_value());
  CHECK(first->size() == VictorDisk::kSectorBytes);
  CHECK(first->front() == 0);

  const auto last_lower = disk.read_sector(0, 79, 12);
  CHECK_FALSE(last_lower.has_value());
  const auto last_upper = disk.read_sector(1, 79, 10);
  REQUIRE(last_upper.has_value());
  CHECK(last_upper->size() == VictorDisk::kSectorBytes);
}

TEST_CASE("Victor disk: a track at one past the final track is not read", "[victordisk][damage]") {
  const VictorDisk disk = VictorDisk::from_sectors(sample_image(kTwoSides));
  CHECK_FALSE(disk.read_sector(1, VictorDisk::kTracks, 0).has_value());
  CHECK_FALSE(disk.read_sector(0, 0, VictorDisk::sectors_of(0, 0)).has_value());
}

namespace {

void number(std::vector<std::uint8_t>& out, std::uint64_t value, int bytes) {
  for (int byte = 0; byte < bytes; ++byte) {
    out.push_back(static_cast<std::uint8_t>(value >> (8 * byte)));
  }
}

// The disk's first side as Applesauce reads it: each track in a turn of 360 a minute, its reversals a little off.
std::vector<std::uint8_t> flux_image(const VictorDisk& disk) {
  constexpr std::uint32_t kTurn = 1'333'333; // ticks of 125 ns
  std::vector<std::uint8_t> raw = {1};
  number(raw, 125'000, 4);
  number(raw, 0, 11);
  for (int track = 0; track < VictorDisk::kTracks; ++track) {
    const VictorDisk::Track& bits = disk.track(0, track);
    std::vector<std::uint8_t> flux;
    std::uint64_t last = 0;
    for (std::uint32_t at = 0; at < bits.bit_count; ++at) {
      if (!bits.bit(at)) {
        continue;
      }
      const std::uint64_t now = (at + 1ULL) * kTurn / bits.bit_count + at % 3;
      std::uint64_t gap = now - last;
      for (; gap >= 0xFF; gap -= 0xFF) {
        flux.push_back(0xFF);
      }
      flux.push_back(static_cast<std::uint8_t>(gap));
      last = now;
    }
    raw.push_back('C');
    raw.push_back(1);
    number(raw, static_cast<std::uint64_t>(track) * 2, 2);
    raw.push_back(1);
    number(raw, kTurn, 4);
    number(raw, flux.size(), 4);
    raw.insert(raw.end(), flux.begin(), flux.end());
  }
  raw.push_back('X');

  std::vector<std::uint8_t> file = {'A', '2', 'R', '3', 0xFF, 0x0A, 0x0D, 0x0A, 'R', 'W', 'C', 'P'};
  number(file, raw.size(), 4);
  file.insert(file.end(), raw.begin(), raw.end());
  return file;
}

} // namespace

TEST_CASE("Victor disk: a flux image's sectors", "[victordisk]") {
  const auto image = sample_image(kOneSide);
  const VictorDisk disk = VictorDisk::from_flux(flux_image(VictorDisk::from_sectors(image)));
  CHECK_FALSE(disk.double_sided());
  const VictorDisk::Sectors sectors = disk.sectors();
  CHECK(sectors.complete);
  CHECK(std::ranges::equal(sectors.image, image));
}

TEST_CASE("Victor disk: a flux image of something else is refused", "[victordisk]") {
  CHECK_THROWS_AS(VictorDisk::from_flux(sample_image(4096)), GcrFormatError);
  VictorDisk empty;
  CHECK_THROWS_AS(VictorDisk::from_flux(flux_image(empty)), GcrFormatError);
}
