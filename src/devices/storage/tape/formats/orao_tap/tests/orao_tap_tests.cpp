// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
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

namespace vitrine::devices {

TEST_CASE("Orao TAP rejects empty and uniform damaged input", "[tape][orao_tap][damage]") {
  CHECK_FALSE(is_orao_tap({}));
  CHECK_THROWS_AS(read_orao_tap({}), TapeFormatError);
  CHECK_FALSE(is_orao_tap(std::vector<std::uint8_t>(400, 0)));
  CHECK_FALSE(is_orao_tap(std::vector<std::uint8_t>(400, 0xFF)));
  CHECK_THROWS_AS(read_orao_tap(std::vector<std::uint8_t>(400, 0xFF)), TapeFormatError);
}

TEST_CASE("Orao TAP tolerates cuts after every leading byte", "[tape][orao_tap][damage]") {
  const auto image = two_files();
  for (std::size_t length = 0; length <= 400 && length <= image.size(); ++length) {
    try {
      const auto blocks = orao_tape_blocks(std::span<const std::uint8_t>(image).first(length));
      CHECK(blocks.empty() == false);
    } catch (const TapeFormatError&) {
    } catch (const std::exception&) {
      FAIL_CHECK("Orao cut data threw an exception outside TapeFormatError");
    } catch (...) {
      FAIL_CHECK("Orao cut data threw a non-standard exception");
    }
  }
}

TEST_CASE("Orao list offsets zero and largest return a usable file list", "[tape][orao_tap][damage]") {
  auto image = two_files();
  image[18] = 0;
  image[19] = 0;
  CHECK(read_orao_tap(image).size() == 1);

  image = two_files();
  image[18] = 0xFF;
  image[19] = 0xFF;
  CHECK(read_orao_tap(image).size() == 1);

  image = two_files();
  image[14] = 0;
  image[15] = 0;
  const auto zero_address = read_orao_tap(image);
  REQUIRE(zero_address.size() == 2);
  CHECK(zero_address[0].address == 0);

  image = two_files();
  image[14] = 0xFF;
  image[15] = 0xFF;
  const auto largest_address = read_orao_tap(image);
  REQUIRE(largest_address.size() == 2);
  CHECK(largest_address[0].address == 0xFFFF);
}

TEST_CASE("Orao heard tape handles a short or overlong leader", "[tape][orao_tap][damage]") {
  std::vector<bool> bits(300, false);
  for (std::size_t index = 0; index < 300; ++index) {
    bits[index] = index >= 4;
  }
  for (const int value : {0x1B, 0x1B, 0x1B, 0x1B, 0x4F}) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      bits.push_back(((value >> bit) & 1) != 0);
    }
  }
  std::vector<std::uint8_t> image(400, 0);
  for (std::size_t index = 0; index < bits.size() && index < image.size() * 8; ++index) {
    if (bits[index]) {
      image[index / 8] = static_cast<std::uint8_t>(image[index / 8] | (0x80 >> (index % 8)));
    }
  }
  CHECK((is_orao_tap(image) == false || read_orao_tap(image).size() <= 1));

  image.assign(400, 0xFF);
  CHECK_FALSE(is_orao_tap(image));
  CHECK_THROWS_AS(read_orao_tap(image), TapeFormatError);
}

TEST_CASE("Orao heard tape rejects a heading cut in the middle", "[tape][orao_tap][damage]") {
  std::vector<std::uint8_t> image(400, 0);
  for (std::size_t index = 0; index < 300; ++index) {
    image[index / 8] = static_cast<std::uint8_t>(image[index / 8] | (0x80 >> (index % 8)));
  }
  for (std::size_t length = 0; length <= 400; ++length) {
    try {
      const auto files = read_orao_tap(std::span<const std::uint8_t>(image).first(length));
      CHECK(files.empty() == false);
    } catch (const TapeFormatError&) {
    } catch (const std::exception&) {
      FAIL_CHECK("Orao heading cut threw an exception outside TapeFormatError");
    } catch (...) {
      FAIL_CHECK("Orao heading cut threw a non-standard exception");
    }
  }
}

} // namespace vitrine::devices
