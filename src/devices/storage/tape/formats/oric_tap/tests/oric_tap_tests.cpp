// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/oric_tap/oric_tap.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {

TEST_CASE("Oric TAP file fields and payload", "[oric_tap]") {
  std::vector<std::uint8_t> file(2, 0x16);
  file.push_back(0x24);
  file.insert(file.end(), {0x00, 0x00, 0x80, 0x01, 0x50, 0x10, 0x50, 0x00, 0x00});
  file.insert(file.end(), {'H', 'E', 'L', 'L', 'O', 0});
  file.insert(file.end(), {0x11, 0x22, 0x33, 0x44});

  REQUIRE(is_oric_tap(file));
  const auto files = parse_oric_tap(file);
  REQUIRE(files.size() == 1);
  CHECK(files[0].offset == 3);
  CHECK(files[0].machine_code());
  CHECK(files[0].autorun == 1);
  CHECK(files[0].start == 0x5000);
  CHECK(files[0].end == 0x5010);
  CHECK(files[0].name == "HELLO");
  CHECK(files[0].header.size() == 9);
  CHECK(files[0].data == std::vector<std::uint8_t>({0x11, 0x22, 0x33, 0x44}));

  const auto blocks = read_oric_tap(file);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].type == TapeBlockType::OricData);
  CHECK(blocks[0].data == files[0].data);
}

TEST_CASE("Oric TAP finds two files and skips a damaged tail", "[oric_tap]") {
  std::vector<std::uint8_t> file;
  file.insert(file.end(), {0x16, 0x16, 0x24});
  file.insert(file.end(), {0, 0, 0, 0, 0x50, 0x01, 0x50, 0x00, 0});
  file.insert(file.end(), {'A', 0, 0xaa, 0xbb});
  file.insert(file.end(), {0x16, 0x24});
  file.insert(file.end(), {0, 0, 0x40, 0, 0x60, 0x00, 0x60, 0x00, 0});
  file.insert(file.end(), {'B', 0, 0xcc});

  const auto files = parse_oric_tap(file);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "A");
  CHECK(files[0].data == std::vector<std::uint8_t>({0xaa, 0xbb}));
  CHECK(files[1].name == "B");
  CHECK(files[1].data == std::vector<std::uint8_t>({0xcc}));
}

TEST_CASE("Oric TAP rejects bad and cut-off images", "[oric_tap]") {
  CHECK_FALSE(is_oric_tap({}));
  CHECK_FALSE(is_oric_tap(std::vector<std::uint8_t>{0x24, 0x16, 0x24}));
  CHECK(parse_oric_tap({}).empty());

  std::vector<std::uint8_t> file = {0x16, 0x16, 0x24, 0, 0};
  CHECK_FALSE(is_oric_tap(file));
  CHECK(parse_oric_tap(file).empty());

  file = {0x16, 0x24, 0, 0, 0, 0, 0x10, 0, 0x10, 0, 0, 0}; // no more than its heading and an empty name
  CHECK(is_oric_tap(file));
  const auto damaged = parse_oric_tap(file);
  REQUIRE(damaged.size() == 1);
  CHECK(damaged[0].data.empty());
}

TEST_CASE("Every Oric TAP prefix is handled at every byte position", "[oric_tap][damage]") {
  std::vector<std::uint8_t> file = {0x16, 0x16, 0x24};
  file.insert(file.end(), {0, 0, 0x80, 0x01, 0x40, 0x00, 0x40, 0x00, 0});
  file.insert(file.end(), {'T', 'A', 'P', 0});
  file.insert(file.end(), {0x11, 0x22, 0x33, 0x44});

  for (std::size_t length = 0; length <= file.size(); ++length) {
    const std::span<const std::uint8_t> prefix(file.data(), length);
    CHECK_NOTHROW(is_oric_tap(prefix));
    std::vector<OricTapFile> parsed;
    CHECK_NOTHROW(parsed = parse_oric_tap(prefix));
    CHECK(parsed.size() <= 1);
    CHECK_NOTHROW(read_oric_tap(prefix));
  }
}

TEST_CASE("Oric TAP header address extremes keep payload sizes usable", "[oric_tap][damage]") {
  const auto parse_addresses = [](std::uint16_t start, std::uint16_t end) {
    std::vector<std::uint8_t> file = {0x16, 0x24};
    file.insert(file.end(), {0, 0, 0x80, 0, static_cast<std::uint8_t>(end >> 8), static_cast<std::uint8_t>(end),
                             static_cast<std::uint8_t>(start >> 8), static_cast<std::uint8_t>(start), 0});
    file.push_back(0);
    const std::size_t length = end >= start ? static_cast<std::size_t>(end - start) + 1 : 0;
    file.insert(file.end(), length, 0xA5);
    return parse_oric_tap(file);
  };

  const auto zero = parse_addresses(0, 0);
  REQUIRE(zero.size() == 1);
  CHECK(zero[0].start == 0);
  CHECK(zero[0].end == 0);
  CHECK(zero[0].data.size() == 1);

  const auto maximum = parse_addresses(0xFFFF, 0xFFFF);
  REQUIRE(maximum.size() == 1);
  CHECK(maximum[0].data.size() == 1);

  const auto backwards = parse_addresses(0xFFFF, 0);
  REQUIRE(backwards.size() == 1);
  CHECK(backwards[0].data.empty());

  const auto span = parse_addresses(0, 0xFFFF);
  REQUIRE(span.size() == 1);
  CHECK(span[0].data.size() == 65'536);
}

TEST_CASE("Oric TAP empty all zero and all FF images are rejected", "[oric_tap][damage]") {
  CHECK_FALSE(is_oric_tap({}));
  CHECK(parse_oric_tap({}).empty());

  for (const std::uint8_t value : {static_cast<std::uint8_t>(0), static_cast<std::uint8_t>(0xFF)}) {
    const std::vector<std::uint8_t> image(300, value);
    CHECK_FALSE(is_oric_tap(image));
    CHECK(parse_oric_tap(image).empty());
    CHECK(read_oric_tap(image).empty());
  }
}

TEST_CASE("Oric TAP names longer than sixty four bytes are bounded", "[oric_tap][damage]") {
  std::vector<std::uint8_t> file = {0x16, 0x24};
  file.insert(file.end(), {0, 0, 0, 0, 0, 1, 0, 0, 0});
  file.insert(file.end(), 64, 'A');
  file.push_back(0);
  file.push_back(0x5A);

  const auto files = parse_oric_tap(file);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name.size() == 64);
  CHECK(files[0].name == std::string(64, 'A'));
  CHECK(files[0].data.size() == 1);

  std::vector<std::uint8_t> without_terminator = {0x16, 0x24};
  without_terminator.insert(without_terminator.end(), {0, 0, 0, 0, 0, 1, 0, 0, 0});
  without_terminator.insert(without_terminator.end(), 70, 'B');
  const auto unterminated = parse_oric_tap(without_terminator);
  REQUIRE(unterminated.size() == 1);
  CHECK(unterminated[0].name.size() == 64);
}

TEST_CASE("Oric TAP reversed and FF fields give no payload outside the file", "[oric_tap][damage]") {
  std::vector<std::uint8_t> file = {0x16, 0x24};
  file.insert(file.end(), {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0xFF, 0xFF, 0xFF});
  file.insert(file.end(), {'X', 0});

  const auto files = parse_oric_tap(file);
  REQUIRE(files.size() == 1);
  CHECK(files[0].start == 0xFFFF);
  CHECK(files[0].end == 0);
  CHECK(files[0].data.empty());
  CHECK(read_oric_tap(file).size() == 1);
}

} // namespace vitrine::devices
