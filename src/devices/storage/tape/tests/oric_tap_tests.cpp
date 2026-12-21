// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/oric_tap/oric_tap.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

std::vector<std::uint8_t> make_tap(const std::string& name, std::uint8_t type,
                                   std::uint8_t autorun, std::uint16_t start,
                                   const std::vector<std::uint8_t>& data) {
  std::vector<std::uint8_t> tap(3, 0x16);
  tap.push_back(0x24);
  const std::uint16_t end = static_cast<std::uint16_t>(start + data.size() - 1);
  tap.insert(tap.end(), {0x00, 0x00, type, autorun,
                        static_cast<std::uint8_t>(end >> 8),
                        static_cast<std::uint8_t>(end),
                        static_cast<std::uint8_t>(start >> 8),
                        static_cast<std::uint8_t>(start),
                        0x00});
  tap.insert(tap.end(), name.begin(), name.end());
  tap.push_back(0);
  tap.insert(tap.end(), data.begin(), data.end());
  return tap;
}

} // namespace

TEST_CASE("Oric .TAP: a minimal file is found and rebuilt with fast encoding", "[orictap]") {
  const auto tap = make_tap("HI", 0x80, 0xC7, 0x0500, {0xA9, 0x01, 0x60, 0xEA});
  REQUIRE(is_oric_tap(tap));
  const auto files = parse_oric_tap(tap);
  REQUIRE(files.size() == 1);
  CHECK(files[0].name == "HI");
  CHECK(files[0].start == 0x0500);
  CHECK(files[0].end == 0x0503);
  CHECK(files[0].machine_code());
  CHECK(files[0].autorun == 0xC7);
  CHECK(files[0].data == std::vector<std::uint8_t>{0xA9, 0x01, 0x60, 0xEA});

  const auto blocks = read_oric_tap(tap);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].type == TapeBlockType::OricData);
  CHECK(blocks[0].data == files[0].data);
  // 259 sync bytes, 0x24, 9 header bytes, 2 name bytes and 0, then 4 data bytes
  const auto& periods = blocks[0].periods;
  CHECK(periods.size() == 1 + (259 + 1 + 9 + 3 + 4) * 27 + 6 + 1 + 1);
  CHECK(periods.front() == 500 * 3500);
  CHECK(periods.back() == 1000 * 3500);
  CHECK(periods[1] == 735);
  CHECK(periods[2] == 735);
  CHECK(periods[3] == 1463);
}

TEST_CASE("Oric .TAP: two files back to back both become blocks", "[orictap]") {
  auto first = make_tap("ONE", 0x00, 0x00, 0x0400, {1, 2, 3});
  auto second = make_tap("TWO", 0x80, 0xC7, 0x0600, {0xA9, 0x00});
  first.insert(first.end(), second.begin(), second.end());

  REQUIRE(is_oric_tap(first));
  const auto files = parse_oric_tap(first);
  REQUIRE(files.size() == 2);
  CHECK(files[0].name == "ONE");
  CHECK(files[0].data == std::vector<std::uint8_t>{1, 2, 3});
  CHECK(files[1].name == "TWO");
  CHECK(files[1].data == std::vector<std::uint8_t>{0xA9, 0x00});
  const auto blocks = read_oric_tap(first);
  REQUIRE(blocks.size() == 2);
  CHECK(blocks[0].data == files[0].data);
  CHECK(blocks[1].data == files[1].data);
}

TEST_CASE("Oric .TAP: truncated headers and data do not crash", "[orictap]") {
  SECTION("truncated header") {
    const std::vector<std::uint8_t> tap = {0x16, 0x16, 0x24, 0x00, 0x00};
    CHECK_FALSE(is_oric_tap(tap));
    CHECK(parse_oric_tap(tap).empty());
    CHECK(read_oric_tap(tap).empty());
  }

  SECTION("truncated data") {
    auto tap = make_tap("SHORT", 0x80, 0x00, 0x0500, {0xA9, 0x01, 0x60, 0xEA});
    tap.resize(tap.size() - 2);
    const auto files = parse_oric_tap(tap);
    REQUIRE(files.size() == 1);
    CHECK(files[0].data.size() == 2);
    CHECK(read_oric_tap(tap).size() == 1);
  }
}
