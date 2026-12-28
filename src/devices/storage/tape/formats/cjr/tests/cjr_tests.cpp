// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;
using Bytes = std::vector<std::uint8_t>;

void add_block(Bytes& image, std::uint8_t number, std::uint16_t address, const Bytes& data) {
  Bytes block = {0x02, 0x2A, number, static_cast<std::uint8_t>(data.size()), static_cast<std::uint8_t>(address >> 8),
                 static_cast<std::uint8_t>(address)};
  block.insert(block.end(), data.begin(), data.end());
  int sum = 0;
  for (const std::uint8_t value : block) {
    sum += value;
  }
  block.push_back(static_cast<std::uint8_t>(sum));
  image.insert(image.end(), block.begin(), block.end());
}
void add_header(Bytes& image, std::string_view name, std::uint8_t type, std::uint8_t speed) {
  Bytes header(26, 0xFF);
  for (std::size_t index = 0; index < 16; ++index) {
    header[index] = index < name.size() ? static_cast<std::uint8_t>(name[index]) : std::uint8_t{0};
  }
  header[16] = type;
  header[17] = speed;
  add_block(image, 0, 0xFFFF, header);
}
void add_end(Bytes& image) { image.insert(image.end(), {0x02, 0x2A, 0xFF, 0xFF, 0x00, 0x00}); }

Bytes program(std::uint8_t speed) {
  Bytes image;
  add_header(image, "GAME", 1, speed);
  add_block(image, 1, 0x0900, {1, 2, 3});
  add_block(image, 2, 0x0903, Bytes(256, 0x55));
  add_end(image);
  return image;
}

} // namespace

TEST_CASE("CJR: files and their headers", "[tape][cjr]") {
  auto image = program(0);
  add_block(image, 0, 0x0102, {0x10, 0x20}); // a second part that the first one loads
  add_end(image);
  REQUIRE(is_cjr(image));
  auto files = cjr_files(image);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "GAME");
  CHECK(files[0].machine_code);
  CHECK_FALSE(files[0].slow);
  CHECK_FALSE(files[0].patches_system);
  CHECK(files[0].address == 0x0900);
  CHECK(files[0].data.size() == 259);
  CHECK(files[0].problem.empty());
  CHECK(files[1].name.empty());
  CHECK(files[1].patches_system);
  CHECK(files[1].data == Bytes{0x10, 0x20});
  CHECK(read_cjr(image).size() == 2);

  image[40] ^= 1;
  files = cjr_files(image);
  CHECK(files.at(0).problem == "a block's sum is wrong");
  image = program(1);
  image.resize(image.size() - 10);
  files = cjr_files(image);
  CHECK(files.at(0).problem == "its last block is missing");
  CHECK(files.at(0).slow);
}

TEST_CASE("CJR: the signal of a byte", "[tape][cjr]") {
  constexpr std::size_t kLeader = 5200 + 128;
  const auto tape = read_cjr(program(0));
  const auto& periods = tape.at(0).periods;
  REQUIRE(periods.size() > kLeader + 100);
  CHECK(periods[0] == 1458);
  CHECK(periods[kLeader - 1] == 1458);
  // 02h at 600 baud: a one, then the bits inverted: a one, a zero, six ones; then three zeros
  std::size_t at = kLeader;
  const auto bit = [&](bool one) {
    for (int half = 0; half < (one ? 8 : 4); ++half) {
      CHECK(periods[at] == (one ? 729 : 1458));
      ++at;
    }
  };
  bit(true);
  bit(true);
  bit(false);
  for (int ones = 0; ones < 6; ++ones) {
    bit(true);
  }
  for (int zeros = 0; zeros < 3; ++zeros) {
    bit(false);
  }
  bit(true); // the next byte's
}

TEST_CASE("CJR: what isn't one", "[tape][cjr]") {
  auto image = program(0);
  image[10] ^= 1;
  CHECK_FALSE(is_cjr(image));
  CHECK_THROWS_AS(read_cjr(image), TapeFormatError);
  CHECK_FALSE(is_cjr({}));
  CHECK_FALSE(is_cjr(Bytes{0x02, 0x2A, 0xFF, 0xFF, 0x00, 0x00}));
}

TEST_CASE("CJR is safe at every prefix of a valid image", "[tape][cjr][damage]") {
  const Bytes image = program(0);

  for (std::size_t length = 0; length <= image.size() && length <= 400; ++length) {
    const std::span<const std::uint8_t> prefix(image.data(), length);
    if (!is_cjr(prefix)) {
      CHECK_THROWS_AS(read_cjr(prefix), TapeFormatError);
    } else {
      try {
        const auto blocks = read_cjr(prefix);
        CHECK(blocks.size() <= 4);
      } catch (const TapeFormatError& error) {
        CHECK_FALSE(std::string(error.what()).empty());
      }
    }
  }
}

TEST_CASE("CJR handles cut block headers and cut block data", "[tape][cjr][damage]") {
  const Bytes image = program(0);

  for (std::size_t offset = 0; offset < 32; ++offset) {
    const Bytes prefix(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(offset));
    CHECK_FALSE((is_cjr(prefix) && prefix.size() < 32));
  }

  for (std::size_t offset = 32; offset <= image.size() && offset <= 70; ++offset) {
    const Bytes prefix(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(offset));
    const auto files = cjr_files(prefix);
    CHECK(files.size() <= 1);
  }

  Bytes cut_data = program(0);
  cut_data.resize(33 + 6 + 1);
  const auto files = cjr_files(cut_data);
  CHECK(files.size() <= 1);
}

TEST_CASE("CJR handles empty, all-zero and all-FF inputs", "[tape][cjr][damage]") {
  CHECK_FALSE(is_cjr(Bytes{}));
  CHECK_THROWS_AS(read_cjr(Bytes{}), TapeFormatError);
  CHECK(cjr_files(Bytes{}).empty());
  CHECK_FALSE(is_cjr(Bytes(300, 0)));
  CHECK_FALSE(is_cjr(Bytes(300, 0xFF)));
  CHECK(cjr_files(Bytes(300, 0)).empty());
  CHECK(cjr_files(Bytes(300, 0xFF)).empty());
  CHECK_THROWS_AS(read_cjr(Bytes(300, 0)), TapeFormatError);
  CHECK_THROWS_AS(read_cjr(Bytes(300, 0xFF)), TapeFormatError);
}
