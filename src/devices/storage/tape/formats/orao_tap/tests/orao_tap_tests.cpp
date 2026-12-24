// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

void add_entry(std::vector<std::uint8_t>& image, std::size_t index, std::string_view name, char type, int address,
               int next) {
  const std::size_t at = 2 + index * 18;
  std::copy(name.begin(), name.end(), image.begin() + static_cast<std::ptrdiff_t>(at + 1));
  image[at + 11] = static_cast<std::uint8_t>(type);
  image[at + 12] = static_cast<std::uint8_t>(address & 0xFF);
  image[at + 13] = static_cast<std::uint8_t>(address >> 8);
  image[at + 16] = static_cast<std::uint8_t>(next & 0xFF);
  image[at + 17] = static_cast<std::uint8_t>(next >> 8);
}

std::vector<std::uint8_t> two_files() {
  std::vector<std::uint8_t> image(360, 0);
  image[0] = 0x68;
  image[1] = 0x01;
  add_entry(image, 0, "CRVI\\     ", 'O', 0x2000, 364);
  add_entry(image, 1, "IGRA      ", 'B', 3, 0);
  image.insert(image.end(), {0xFF, 0xFF, 0x7F, 0x01, 0xFF, 0x7F, 0x02});
  return image;
}

} // namespace

TEST_CASE("Orao TAP: its files", "[tape][orao_tap]") {
  const auto image = two_files();
  REQUIRE(is_orao_tap(image));
  const auto files = read_orao_tap(image);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "CRVIĆ");
  CHECK_FALSE(files[0].basic);
  CHECK(files[0].address == 0x2000);
  CHECK(files[0].first_bit == 360 * 8);
  CHECK(files[0].bits == 4 * 8);
  CHECK(files[1].name == "IGRA");
  CHECK(files[1].basic);
  CHECK(files[1].bits == 3 * 8);
}

TEST_CASE("Orao TAP: what isn't one", "[tape][orao_tap]") {
  CHECK_FALSE(is_orao_tap({}));
  auto image = two_files();
  image[360] = 0;
  CHECK_FALSE(is_orao_tap(image));
  CHECK_THROWS_AS(orao_tape_blocks(image), TapeFormatError);
  // a next file outside the image is none
  image = two_files();
  image[2 + 17] = 0x20;
  CHECK(read_orao_tap(image).size() == 1);
}

TEST_CASE("Orao TAP: the tape", "[tape][orao_tap]") {
  const auto blocks = orao_tape_blocks(two_files());
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data == std::vector<std::uint8_t>{0xFF, 0xFF, 0x7F, 0x01});
  const auto& periods = blocks[0].periods;
  REQUIRE(periods.size() == 4 * 8 * 2);
  // 7F: seven ones, then a zero, each a low half and a high one
  CHECK(periods[2 * 16] == 1349);
  CHECK(periods[2 * 16 + 14] == 714);
  CHECK(periods[2 * 16 + 15] == 714);
  CHECK(blocks[0].levels[0] == 0);
  CHECK(blocks[0].levels[1] == 1);
}

TEST_CASE("Orao TAP: a tape as it was heard", "[tape][orao_tap]") {
  // the bits, the highest of a byte first: four of noise, a leader, a zero, and a heading that starts
  // where it likes
  std::vector<bool> bits = {false, true, false, false};
  bits.insert(bits.end(), 300, true);
  bits.push_back(false);
  const auto add_byte = [&bits](int value) {
    for (int bit = 0; bit < 8; ++bit) {
      bits.push_back(((value >> bit) & 1) != 0);
    }
  };
  for (const int value : {0x1B, 0x1B, 0x1B, 0x1B, 0x4F}) {
    add_byte(value);
  }
  for (const char character : std::string_view("ROCKY     ")) {
    add_byte(character);
  }
  for (const int value : {0x00, 0x00, 0x02}) {
    add_byte(value);
  }
  std::vector<std::uint8_t> image(400, 0);
  for (std::size_t index = 0; index < bits.size(); ++index) {
    if (bits[index]) {
      image[index / 8] = static_cast<std::uint8_t>(image[index / 8] | (0x80 >> (index % 8)));
    }
  }
  REQUIRE(is_orao_tap(image));
  const auto files = read_orao_tap(image);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "ROCKY");
  CHECK(files[0].address == 0x200);
  CHECK(files[0].bits == image.size() * 8);
  CHECK(orao_tape_blocks(image).front().periods.front() == 714);
}
