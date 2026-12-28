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

} // namespace vitrine::devices
