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

} // namespace vitrine::devices
