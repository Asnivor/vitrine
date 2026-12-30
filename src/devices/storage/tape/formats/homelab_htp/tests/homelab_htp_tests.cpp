// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

std::vector<std::uint8_t> htp_file(std::string_view name, int address, const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> image(256, 0);
  image.push_back(0xA5);
  image.insert(image.end(), name.begin(), name.end());
  image.push_back(0);
  for (const int value : {address, static_cast<int>(data.size())}) {
    image.push_back(static_cast<std::uint8_t>(value & 0xFF));
    image.push_back(static_cast<std::uint8_t>(value >> 8));
  }
  int sum = 0;
  for (const std::uint8_t value : data) {
    image.push_back(value);
    sum += value;
  }
  image.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  return image;
}

} // namespace

TEST_CASE("HomeLab HTP: its files", "[tape][homelab_htp]") {
  auto image = htp_file("J@T[K", 0x5000, {1, 2, 255});
  REQUIRE(is_homelab_htp(image));
  const auto second = htp_file("B", 0x4016, {7});
  image.insert(image.end(), second.begin(), second.end());
  image.push_back(0);
  const auto files = read_homelab_htp(image);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "JÁTÉK");
  CHECK(files[0].address == 0x5000);
  CHECK(files[0].data == std::vector<std::uint8_t>{1, 2, 255});
  CHECK(files[0].whole);
  CHECK(files[1].name == "B");
  CHECK(files[1].address == 0x4016);
}

TEST_CASE("HomeLab HTP: damaged files", "[tape][homelab_htp]") {
  auto image = htp_file("A", 0x5000, {1, 2, 3});
  image.back() = 0;
  CHECK_FALSE(is_homelab_htp(image)); // its sum
  CHECK_FALSE(read_homelab_htp(image).front().whole);
  image.resize(image.size() - 2); // the sum and the last byte
  const auto blocks = homelab_tape_blocks(image);
  REQUIRE(blocks.size() == 1);
  const auto& data = blocks.front().data;
  REQUIRE(data.size() == image.size() + 3);
  CHECK(data[data.size() - 3] == 0);
  CHECK(data[data.size() - 2] == 3); // the sum of what there is
  CHECK(data.back() == 0);
  CHECK_FALSE(is_homelab_htp({}));
  CHECK_THROWS_AS(read_homelab_htp(std::vector<std::uint8_t>(300, 0)), TapeFormatError);
  CHECK_THROWS_AS(homelab_tape_blocks(std::vector<std::uint8_t>{0xA5, 0}), TapeFormatError);
  CHECK_THROWS_AS(read_homelab_htp(htp_file("A", 0xFFFF, {1, 2})), TapeFormatError);
}

TEST_CASE("HomeLab HTP: the tape", "[tape][homelab_htp]") {
  const auto blocks = homelab_tape_blocks(htp_file("A", 0x5000, {0xFF}));
  REQUIRE(blocks.size() == 1);
  const auto& periods = blocks[0].periods;
  const auto& levels = blocks[0].levels;
  REQUIRE(periods.size() == levels.size());
  constexpr int kCell = 655;
  // a pulse to begin with, then zeros: seven quiet cells and a pulse
  CHECK(periods[0] == 3 * kCell);
  CHECK(periods[1] == kCell);
  CHECK(levels[1] == 1);
  CHECK(periods[2] == 7 * kCell);
  CHECK(periods[3] == kCell);
  // every bit has one pulse, and a one has another
  int ones = 0;
  for (const std::uint8_t value : blocks[0].data) {
    for (int bit = 0; bit < 8; ++bit) {
      ones += (value >> bit) & 1;
    }
  }
  const auto pulses = std::count(levels.begin(), levels.end(), std::uint8_t{1});
  CHECK(static_cast<std::size_t>(pulses) == 1 + blocks[0].data.size() * 8 + static_cast<std::size_t>(ones));
}

TEST_CASE("HomeLab HTP: every prefix through the file end is bounded", "[tape][homelab_htp][damage]") {
  const auto image = htp_file("A", 0x5000, {1, 2, 3});
  for (std::size_t length = 0; length <= image.size(); ++length) {
    const std::vector<std::uint8_t> cut(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(length));
    try {
      const auto files = read_homelab_htp(cut);
      CHECK_FALSE(files.empty());
      for (const HomelabFile& file : files) {
        CHECK(file.data.size() <= 65535);
      }
    } catch (const TapeFormatError&) {
    } catch (...) {
      FAIL("HomeLab HTP reading a cut raised an exception other than TapeFormatError");
    }
  }
}

TEST_CASE("HomeLab HTP: address and length extremes are checked", "[tape][homelab_htp][damage]") {
  CHECK_THROWS_AS(read_homelab_htp(htp_file("A", 0xFFFF, {1, 2})), TapeFormatError);
  CHECK_THROWS_AS(read_homelab_htp(htp_file("A", 0xFFFF, {})), TapeFormatError);

  const auto largest = htp_file("A", 0, std::vector<std::uint8_t>(65535, 0xAA));
  const auto files = read_homelab_htp(largest);
  REQUIRE(files.size() == 1);
  CHECK(files.front().address == 0);
  CHECK(files.front().data.size() == 65535);
  CHECK(files.front().whole);

  CHECK_THROWS_AS(read_homelab_htp(htp_file("A", 0, {})), TapeFormatError);
}

TEST_CASE("HomeLab HTP: name length at zero and 255 characters", "[tape][homelab_htp][damage]") {
  const auto longest = htp_file(std::string(255, 'N'), 0x2000, {0x55});
  CHECK(is_homelab_htp(longest));

  const auto overlong = htp_file(std::string(256, 'N'), 0x2000, {0x55});
  CHECK_FALSE(is_homelab_htp(overlong));
  CHECK_THROWS_AS(read_homelab_htp(overlong), TapeFormatError);

  const auto nameless = htp_file("", 0x2000, {0x55});
  CHECK(is_homelab_htp(nameless));
  CHECK(read_homelab_htp(nameless).front().name.empty());
}

TEST_CASE("HomeLab HTP: empty and constant images are rejected", "[tape][homelab_htp][damage]") {
  CHECK_FALSE(is_homelab_htp(std::vector<std::uint8_t>{}));
  CHECK_FALSE(is_homelab_htp(std::vector<std::uint8_t>(300, 0)));
  CHECK_FALSE(is_homelab_htp(std::vector<std::uint8_t>(300, 0xFF)));
  CHECK_THROWS_AS(read_homelab_htp(std::vector<std::uint8_t>{}), TapeFormatError);
  CHECK_THROWS_AS(homelab_tape_blocks(std::vector<std::uint8_t>(300, 0xFF)), TapeFormatError);
}
