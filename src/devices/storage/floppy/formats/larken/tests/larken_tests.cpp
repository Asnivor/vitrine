// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/larken/larken.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

TEST_CASE("Larken image size and blank directory", "[floppy][larken]") {
  CHECK(kLarkenTracks == 80);
  CHECK(kLarkenTrackBytes == 1984);
  CHECK(kLarkenImageBytes == 158720);
  const auto blank = blank_larken_image();
  REQUIRE(blank.size() == kLarkenImageBytes);
  CHECK(is_larken_image(blank));
  const auto directory = read_larken_directory(blank);
  CHECK(directory.files.empty());
  CHECK(directory.free_tracks == 79);
}

TEST_CASE("Larken directory decodes names, track maps and headers", "[floppy][larken]") {
  auto image = blank_larken_image();
  image[24 + 3] = 0x80;
  image[24 + 4] = 0x80;
  const std::size_t cell = 24 + 80;
  image[cell] = 0xFF;
  const std::string name = "TEST";
  for (std::size_t i = 0; i < name.size(); ++i) {
    image[cell + 1 + i] = static_cast<std::uint8_t>(0x26 + (name[i] - 'A'));
  }
  image[cell + 10] = 0xFD;
  image[cell + 11] = 0x83;
  image[cell + 12] = 0x84;
  image[cell + 13] = 0xF9;

  for (const int track : {3, 4}) {
    const std::size_t header = static_cast<std::size_t>(track) * kLarkenTrackBytes;
    image[header] = 0xFF;
    image[header + 1] = static_cast<std::uint8_t>(track);
  }
  image[3 * kLarkenTrackBytes + 14] = 0x34;
  image[3 * kLarkenTrackBytes + 15] = 0x12;
  image[4 * kLarkenTrackBytes + 14] = 2;
  image[4 * kLarkenTrackBytes + 15] = 0;

  const auto directory = read_larken_directory(image);
  REQUIRE(directory.files.size() == 1);
  const auto& file = directory.files[0];
  CHECK(file.name == "TEST");
  CHECK(file.tracks == std::vector<int>{3, 4});
  CHECK(file.blocks == 2);
  CHECK(file.size == 0x1234 + 2);
  CHECK(directory.free_tracks == 77);
}

TEST_CASE("Larken damaged and wrong-sized images are safe", "[floppy][larken]") {
  CHECK_FALSE(is_larken_image(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_larken_image(std::vector<std::uint8_t>(kLarkenImageBytes - 1)));
  CHECK(read_larken_directory(std::vector<std::uint8_t>(100)).files.empty());
  CHECK(read_larken_directory({}).free_tracks == 0);
  CHECK(read_larken_directory(blank_larken_image()).files.empty());
}

TEST_CASE("Larken every first-byte cut is the wrong size", "[floppy][larken][damage]") {
  const auto valid = blank_larken_image();
  for (std::size_t length = 0; length <= 300; ++length) {
    const std::vector<std::uint8_t> prefix(valid.begin(), valid.begin() + static_cast<std::ptrdiff_t>(length));
    CHECK_FALSE(is_larken_image(prefix));
    const auto directory = read_larken_directory(prefix);
    CHECK(directory.files.empty());
    CHECK(directory.free_tracks == 0);
  }
}

TEST_CASE("Larken directory cell track bytes at zero and the largest values are bounded", "[floppy][larken][damage]") {
  auto image = blank_larken_image();
  const std::size_t cell = 24 + 80;
  image[cell] = 0xFF;
  image[cell + 10] = 0xFD;

  image[cell + 11] = 0;
  image[cell + 12] = 0x7F;
  image[cell + 13] = 0x80;
  image[cell + 14] = 0x81;
  image[cell + 15] = 0xFF;
  image[cell + 16] = 0xF9;

  const std::size_t header = kLarkenTrackBytes;
  image[header] = 0xFF;
  image[header + 1] = 1;
  image[header + 14] = 0xFF;
  image[header + 15] = 0xFF;

  const auto directory = read_larken_directory(image);
  REQUIRE(directory.files.size() == 1);
  CHECK(directory.files[0].tracks == std::vector<int>{1});
  CHECK(directory.files[0].blocks == 5);
  CHECK(directory.files[0].size == 65535);
}

TEST_CASE("Larken all-FF and all-zero images are usable as directories", "[floppy][larken][damage]") {
  const std::vector<std::uint8_t> all_ff(kLarkenImageBytes, 0xFF);
  REQUIRE(is_larken_image(all_ff));
  const auto ff_directory = read_larken_directory(all_ff);
  CHECK(ff_directory.files.empty());
  CHECK(ff_directory.free_tracks == 0);

  const std::vector<std::uint8_t> all_zero(kLarkenImageBytes, 0);
  REQUIRE(is_larken_image(all_zero));
  const auto zero_directory = read_larken_directory(all_zero);
  CHECK(zero_directory.files.empty());
  CHECK(zero_directory.free_tracks == 79);
}

TEST_CASE("Larken an empty image produces an empty directory", "[floppy][larken][damage]") {
  CHECK_FALSE(is_larken_image(std::vector<std::uint8_t>{}));
  const auto directory = read_larken_directory(std::vector<std::uint8_t>{});
  CHECK(directory.files.empty());
  CHECK(directory.free_tracks == 0);
}

TEST_CASE("Larken header lengths of zero and 65535 are taken literally", "[floppy][larken][damage]") {
  auto image = blank_larken_image();
  const std::size_t cell = 24 + 80;
  image[cell] = 0xFF;
  image[cell + 10] = 0xFD;
  image[cell + 11] = 0x81;
  image[cell + 12] = 0x82;
  image[cell + 13] = 0xF9;

  image[kLarkenTrackBytes] = 0xFF;
  image[kLarkenTrackBytes + 1] = 1;
  image[kLarkenTrackBytes + 14] = 0;
  image[kLarkenTrackBytes + 15] = 0;

  image[2 * kLarkenTrackBytes] = 0xFF;
  image[2 * kLarkenTrackBytes + 1] = 2;
  image[2 * kLarkenTrackBytes + 14] = 0xFF;
  image[2 * kLarkenTrackBytes + 15] = 0xFF;

  const auto directory = read_larken_directory(image);
  REQUIRE(directory.files.size() == 1);
  CHECK(directory.files[0].tracks == std::vector<int>{1, 2});
  CHECK(directory.files[0].blocks == 2);
  CHECK(directory.files[0].size == 65535);
}

} // namespace vitrine::devices
