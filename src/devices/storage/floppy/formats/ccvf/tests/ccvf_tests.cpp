// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/ccvf/ccvf.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using namespace vitrine::devices;

TEST_CASE("CCVF: a disk there and back", "[ccvf]") {
  CcvfDisk disk;
  disk.heading = "Compucolor Virtual Floppy Disk Image\r\nLabel TEST\r\n";
  for (std::size_t index = 0; index < disk.levels.size(); ++index) {
    disk.levels[index] = static_cast<std::uint8_t>(index * 5 + index / kCcvfTrackBytes);
  }
  const auto image = write_ccvf(disk);
  CHECK(is_ccvf(image));
  const CcvfDisk again = read_ccvf(image);
  CHECK(again.levels == disk.levels);
  CHECK(again.heading == disk.heading);
  CHECK(write_ccvf(again) == image);
}

TEST_CASE("CCVF: what isn't one", "[ccvf]") {
  const auto bytes = [](const std::string& text) { return std::vector<std::uint8_t>(text.begin(), text.end()); };
  const std::string name = "Compucolor Virtual Floppy Disk Image\n";
  CHECK_FALSE(is_ccvf(bytes("Compucolor")));
  CHECK_THROWS_AS(read_ccvf(bytes("something else, of another kind altogether")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name)), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 41\n00\n")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 0\nXY\n")), std::runtime_error);
  CHECK_THROWS_AS(read_ccvf(bytes(name + "Track 0\n" + std::string(4000, '0') + "\n")), std::runtime_error);
  CHECK(read_ccvf(bytes(name + "Track 1\n5A\n")).levels[kCcvfTrackBytes] == 0x5A);
}

namespace {

void set_level(CcvfDisk& disk, std::size_t track, std::size_t bit, bool level) {
  std::uint8_t& byte = disk.levels[track * kCcvfTrackBytes + bit / 8];
  const std::uint8_t mask = static_cast<std::uint8_t>(1 << (bit % 8));
  if (level) {
    byte |= mask;
  } else {
    byte &= static_cast<std::uint8_t>(~mask);
  }
}

std::uint16_t test_crc(std::uint16_t crc, std::uint8_t byte) {
  // FCS uses CRC-CCITT: initialise at 0xFFFF and divide with polynomial 0x1021.
  crc = static_cast<std::uint16_t>(crc ^ static_cast<std::uint16_t>(byte << 8));
  for (int bit = 0; bit < 8; ++bit) {
    crc = (crc & 0x8000) != 0 ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021) : static_cast<std::uint16_t>(crc << 1);
  }
  return crc;
}

std::size_t encode_character(CcvfDisk& disk, std::size_t track, std::size_t bit, std::uint8_t character) {
  set_level(disk, track, bit, false); // the serial start bit
  for (int index = 0; index < 8; ++index) {
    set_level(disk, track, bit + 1 + static_cast<std::size_t>(index),
              (character & static_cast<std::uint8_t>(1 << index)) != 0);
  }
  set_level(disk, track, bit + 9, true); // the serial stop bit
  return bit + 10;
}

std::size_t encode_sector(CcvfDisk& disk, std::size_t track, std::size_t bit, std::uint8_t sector,
                          const std::array<std::uint8_t, kFcsSectorBytes>& data, bool corrupt_check) {
  std::size_t at = encode_character(disk, track, bit, 0x55);
  at = encode_character(disk, track, at, static_cast<std::uint8_t>(track));
  at = encode_character(disk, track, at, sector);
  std::uint16_t crc = test_crc(0xFFFF, 0x55);
  crc = test_crc(crc, static_cast<std::uint8_t>(track));
  crc = test_crc(crc, sector);
  at = encode_character(disk, track, at, static_cast<std::uint8_t>(crc >> 8));
  at = encode_character(disk, track, at, static_cast<std::uint8_t>(crc));

  at = encode_character(disk, track, at, 0x5A);
  crc = test_crc(0xFFFF, 0x5A);
  for (std::uint8_t byte : data) {
    at = encode_character(disk, track, at, byte);
    crc = test_crc(crc, byte);
  }
  at = encode_character(disk, track, at, static_cast<std::uint8_t>(crc >> 8));
  at = encode_character(disk, track, at,
                        static_cast<std::uint8_t>((static_cast<std::uint16_t>(crc) ^ (corrupt_check ? 1 : 0))));
  return at;
}

} // namespace

TEST_CASE("CCVF: the writer keeps the complete text track layout", "[ccvf]") {
  CcvfDisk disk;
  disk.heading = "Compucolor Virtual Floppy Disk Image\r\nLabel ONE\r\n";
  std::ranges::fill(disk.levels, 0);

  const auto image = write_ccvf(disk);
  const auto text = std::string(image.begin(), image.end());
  CHECK(text.starts_with("Compucolor Virtual Floppy Disk Image\r\n"));
  CHECK(text.find("Label ONE\r\n") != std::string::npos);
  CHECK(text.find("Track 40\r\n") != std::string::npos);

  std::size_t track_lines = 0;
  std::size_t position = 0;
  while ((position = text.find("Track ", position)) != std::string::npos) {
    ++track_lines;
    position += 6;
  }
  CHECK(track_lines == kCcvfTracks);

  const CcvfDisk again = read_ccvf(image);
  CHECK(again.levels[kCcvfTrackBytes] == 0);
  CHECK(again.levels[kCcvfTracks * kCcvfTrackBytes - 1] == 0);
}

TEST_CASE("CCVF: FCS sectors accept a correct serial check and reject corruption", "[ccvf]") {
  CcvfDisk disk;
  std::ranges::fill(disk.levels, 0xFF);
  std::array<std::uint8_t, kFcsSectorBytes> good_data{};
  for (std::size_t index = 0; index < good_data.size(); ++index) {
    good_data[index] = static_cast<std::uint8_t>(index);
  }
  encode_sector(disk, 1, 64, 0, good_data, false);

  std::array<std::uint8_t, kFcsSectorBytes> bad_data{};
  bad_data.fill(0xA5);
  encode_sector(disk, 2, 64, 0, bad_data, true);

  const FcsSectors sectors = read_fcs_sectors(disk);
  CHECK(sectors.good[0]);
  CHECK(sectors.bytes[0] == 0);
  CHECK(sectors.bytes[127] == 127);
  CHECK_FALSE(sectors.good[10]);
}

TEST_CASE("CCVF: FCS sector numbers outside ten reject the heading", "[ccvf]") {
  CcvfDisk disk;
  std::ranges::fill(disk.levels, 0xFF);
  std::array<std::uint8_t, kFcsSectorBytes> data{};
  data.fill(0x6C);
  encode_sector(disk, 1, 64, 10, data, false);

  const FcsSectors sectors = read_fcs_sectors(disk);
  CHECK_FALSE(sectors.good[0]);
  CHECK_FALSE(sectors.good[9]);
}
