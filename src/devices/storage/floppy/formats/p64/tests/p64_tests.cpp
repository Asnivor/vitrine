// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/p64/p64.h"
#include "devices/storage/floppy/media/gcr_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace {

std::uint32_t test_crc32(std::span<const std::uint8_t> data) {
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320u : 0);
    }
  }
  return crc ^ 0xFFFFFFFFu;
}

void put_test_le32(std::vector<std::uint8_t>& data, std::size_t at, std::uint32_t value) {
  for (int byte = 0; byte < 4; ++byte) {
    data[at + static_cast<std::size_t>(byte)] = static_cast<std::uint8_t>(value >> (8 * byte));
  }
}

std::uint32_t test_le32(std::span<const std::uint8_t> data, std::size_t at) {
  return static_cast<std::uint32_t>(data[at]) | (static_cast<std::uint32_t>(data[at + 1]) << 8) |
         (static_cast<std::uint32_t>(data[at + 2]) << 16) | (static_cast<std::uint32_t>(data[at + 3]) << 24);
}

void refresh_test_checksums(std::vector<std::uint8_t>& data) {
  const std::size_t chunk_size = test_le32(data, 16);
  put_test_le32(data, 20, test_crc32(std::span(data).subspan(24, chunk_size)));

  std::size_t at = 24;
  while (at < 24 + chunk_size) {
    const std::uint32_t body_size = test_le32(data, at + 4);
    put_test_le32(data, at + 8, test_crc32(std::span(data).subspan(at + 12, body_size)));
    at += 12 + body_size;
  }
}

} // namespace

namespace vitrine::devices {

TEST_CASE("P64 header, half-track pulses and both sides", "[floppy][p64]") {
  P64Image image;
  image.write_protected = true;
  image.sides = 2;
  image.add_pulse(0, 2, 100, 0xFFFFFFFFu);
  image.add_pulse(0, 2, 500, 0x12345678u);
  image.add_pulse(0, 2, 500, 0xFEDCBA98u);
  image.add_pulse(1, 85, P64Image::kRotation + 25, 0x80000000u);

  const auto file = write_p64(image);
  REQUIRE(is_p64(file));
  REQUIRE(file.size() >= 24);
  CHECK(file[0] == 'P');
  CHECK(file[7] == '1');
  CHECK(file[12] == 3); // bit 0 write protected, bit 1 two sides
  const auto parsed = parse_p64(file);
  CHECK(parsed.write_protected);
  CHECK(parsed.sides == 2);
  const auto& first = parsed.tracks[0][2];
  REQUIRE(first.size() == 2);
  CHECK(first[0].position == 100);
  CHECK(first[0].strength == 0xFFFFFFFFu);
  CHECK(first[1].position == 500);
  CHECK(first[1].strength == 0xFEDCBA98u);
  const auto& last = parsed.tracks[1][85];
  REQUIRE(last.size() == 1);
  CHECK(last[0].position == 25); // 16 MHz ticks wrap once at 3,200,000

  const auto disk = load_p64(file);
  CHECK(disk.write_protected);
  CHECK(disk.double_sided);
  CHECK(disk.tracks[0].zone == 3);
  CHECK(disk.second_side[83].zone == gcr_zone(42));
  CHECK(write_p64(parse_p64(file)) == file);
}

TEST_CASE("P64 weak pulses, empty tracks and the same pulse twice", "[floppy][p64]") {
  P64Image image;
  image.add_pulse(0, 36, 1000, 0x7FFFFFFFu);
  image.add_pulse(0, 36, 2000, 0xFFFFFFFFu);
  image.add_pulse(0, 36, 2000, 0x12345678u);
  const auto disk = load_p64(write_p64(image));
  CHECK(disk.tracks[34].bits.empty()); // half-track 36 is tracks[34]
  CHECK(disk.tracks[34].bit_count == 0);
  const auto parsed = parse_p64(write_p64(image));
  REQUIRE(parsed.tracks[0][36].size() == 2);
  CHECK(parsed.tracks[0][36][1].strength == 0x12345678u);
}

TEST_CASE("P64 damaged input is refused safely", "[floppy][p64]") {
  CHECK_FALSE(is_p64(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(load_p64(std::vector<std::uint8_t>{}), GcrFormatError);

  P64Image image;
  image.add_pulse(0, 2, 100, 0xFFFFFFFFu);
  auto damaged = write_p64(image);
  CHECK_THROWS_AS(parse_p64(std::span(damaged).first(23)), GcrFormatError);
  damaged[0] = 'X';
  CHECK_FALSE(is_p64(damaged));
  CHECK_THROWS_AS(parse_p64(damaged), GcrFormatError);

  damaged = write_p64(image);
  damaged[40] ^= 1; // the header's chunk data checksum then cannot match
  CHECK_THROWS_AS(parse_p64(damaged), GcrFormatError);

  auto wrong_size = write_p64(image);
  wrong_size.resize(24);
  wrong_size[16] = 1;
  wrong_size[17] = 0;
  wrong_size[18] = 0;
  wrong_size[19] = 0;
  CHECK_THROWS_AS(parse_p64(wrong_size), GcrFormatError);
}

TEST_CASE("P64 uses the C64 speed zone at each whole-track boundary", "[floppy][p64]") {
  P64Image image;
  // Every half-track is present, but only the zone selected at each boundary matters here.
  image.sides = 1;
  const auto disk = load_p64(write_p64(image));

  CHECK(disk.tracks[0].zone == 3);  // half-track 2 is track 1, zone 3
  CHECK(disk.tracks[34].zone == 2); // half-track 36 is track 18
  CHECK(disk.tracks[59].zone == 1); // half-track 61 is track 30.5
  CHECK(disk.tracks[82].zone == 0); // half-track 84 is track 42
}

TEST_CASE("P64 converts a one-cell pattern to the middle of a GCR revolution", "[floppy][p64]") {
  GcrDisk disk;
  disk.tracks[0].bit_count = 8;
  disk.tracks[0].bits = {0x10}; // one 1 bit at bit 3, counted 0 to 7

  const auto image = parse_p64(to_p64(disk));
  const auto& pulses = image.tracks[0][2];

  REQUIRE(pulses.size() == 1);
  // 8 bits divide 3,200,000 ticks equally, and bit 3 starts 400,000 ticks after the
  // reference point. The pulse is placed in the middle of that cell, at 200,000 more.
  CHECK(pulses[0].position == 1'400'000u);
  CHECK(pulses[0].strength == 0xFFFFFFFFu);
}

TEST_CASE("P64 pulses sort around the revolution and the same place replaces strength", "[floppy][p64]") {
  P64Image image;
  image.add_pulse(0, 18, P64Image::kRotation + 700, 1u);
  image.add_pulse(0, 18, 200, 2u);
  image.add_pulse(0, 18, 500, 3u);
  image.add_pulse(0, 18, 500, 4u);

  const auto& pulses = image.tracks[0][18];
  REQUIRE(pulses.size() == 3);
  CHECK(pulses[0].position == 200);
  CHECK(pulses[1].position == 500);
  CHECK(pulses[1].strength == 4u);
  CHECK(pulses[2].position == 700);
  CHECK(pulses[2].strength == 1u);
}

TEST_CASE("P64 a written GCR track survives a savestate restore unchanged", "[floppy][p64]") {
  P64Image image;
  image.sides = 1;
  GcrDisk original = load_p64(write_p64(image));
  original.dirty = true;
  original.tracks[0].bit_count = 8;
  original.tracks[0].bits = {0xA5};

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  original.sync_writes(writer);

  GcrDisk restored = load_p64(write_p64(image));
  restored.dirty = false;
  auto reader = emu::StateArchive::reader(state);
  restored.sync_writes(reader);

  CHECK(restored.dirty);
  CHECK(restored.tracks[0].bit_count == 8);
  CHECK(restored.tracks[0].bits == std::vector<std::uint8_t>{0xA5});
  CHECK(restored.tracks[0].zone == original.tracks[0].zone);
}

TEST_CASE("P64 every first part of a valid file is cut short", "[floppy][p64][damage]") {
  P64Image image;
  image.add_pulse(0, 2, 100, 0xFFFFFFFFu);
  const auto file = write_p64(image);
  for (std::size_t length = 0; length <= 300; ++length) {
    const auto cut = std::span(file).first(length);
    if (cut.size() >= 24 && is_p64(cut)) {
      CHECK_THROWS_AS(parse_p64(cut), GcrFormatError);
    } else {
      CHECK_FALSE(is_p64(cut));
      CHECK_THROWS_AS(parse_p64(cut), GcrFormatError);
    }
  }
}

TEST_CASE("P64 empty zero and FF files are refused", "[floppy][p64][damage]") {
  CHECK_FALSE(is_p64(std::vector<std::uint8_t>{}));
  CHECK_THROWS_AS(parse_p64(std::vector<std::uint8_t>{}), GcrFormatError);
  CHECK_FALSE(is_p64(std::vector<std::uint8_t>(24, 0)));
  CHECK_FALSE(is_p64(std::vector<std::uint8_t>(24, 0xFF)));
  CHECK_THROWS_AS(parse_p64(std::vector<std::uint8_t>(24, 0)), GcrFormatError);
  CHECK_THROWS_AS(parse_p64(std::vector<std::uint8_t>(24, 0xFF)), GcrFormatError);
}

TEST_CASE("P64 header fields reject wrong version and cut short chunks", "[floppy][p64][damage]") {
  P64Image image;
  auto damaged = write_p64(image);
  damaged[8] = 0xFF;
  damaged[9] = 0xFF;
  damaged[10] = 0xFF;
  damaged[11] = 0xFF;
  CHECK_THROWS_AS(parse_p64(damaged), GcrFormatError);

  damaged = write_p64(image);
  damaged[16] = 0xFF;
  damaged[17] = 0xFF;
  damaged[18] = 0xFF;
  damaged[19] = 0xFF;
  CHECK_THROWS_AS(parse_p64(damaged), GcrFormatError);

  damaged = write_p64(image);
  damaged[12] = UINT32_MAX;
  damaged[13] = UINT32_MAX >> 8;
  damaged[14] = UINT32_MAX >> 16;
  damaged[15] = 0xFF;
  CHECK_NOTHROW(parse_p64(damaged));
}

TEST_CASE("P64 chunk headers and data cannot point beyond the file", "[floppy][p64][damage]") {
  P64Image image;
  image.add_pulse(0, 2, 100, 0xFFFFFFFFu);
  auto damaged = write_p64(image);
  for (std::size_t length = 24; length < damaged.size() && length < 300; ++length) {
    const auto cut = std::span(damaged).first(length);
    CHECK_THROWS_AS(parse_p64(cut), GcrFormatError);
  }

  damaged[28] = 0xFF;
  damaged[29] = 0xFF;
  damaged[30] = 0xFF;
  damaged[31] = 0xFF;
  CHECK_THROWS_AS(parse_p64(damaged), GcrFormatError);
}

} // namespace vitrine::devices
