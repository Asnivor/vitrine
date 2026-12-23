// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/archive/lha/lha.h"

#include <catch2/catch_test_macros.hpp>

#include <string_view>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint16_t arc(std::string_view text) {
  std::uint16_t crc = 0;
  for (const char c : text) {
    crc ^= static_cast<std::uint8_t>(c);
    for (int i = 0; i < 8; ++i) {
      crc = static_cast<std::uint16_t>((crc & 1) != 0 ? crc >> 1 ^ 0xA001 : crc >> 1);
    }
  }
  return crc;
}

// A stored file (or a folder) with the oldest kind of header.
void put(Bytes& out, std::string_view method, std::string_view name, std::string_view data, std::uint16_t sum) {
  Bytes h;
  h.insert(h.end(), method.begin(), method.end());
  const auto number = [&](std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) {
      h.push_back(static_cast<std::uint8_t>(v >> 8 * i));
    }
  };
  number(static_cast<std::uint32_t>(data.size()), 4);
  number(static_cast<std::uint32_t>(data.size()), 4);
  number((1992u - 1980) << 25 | 3u << 21 | 4u << 16 | 12u << 11 | 30u << 5 | 5, 4);
  h.push_back(0x20);
  h.push_back(0); // the header's level
  h.push_back(static_cast<std::uint8_t>(name.size()));
  h.insert(h.end(), name.begin(), name.end());
  number(sum, 2);
  std::uint8_t check = 0;
  for (const auto b : h) {
    check = static_cast<std::uint8_t>(check + b);
  }
  out.push_back(static_cast<std::uint8_t>(h.size()));
  out.push_back(check);
  out.insert(out.end(), h.begin(), h.end());
  out.insert(out.end(), data.begin(), data.end());
}

} // namespace

TEST_CASE("LHA: files and folders come out with their paths and dates", "[lha]") {
  Bytes a;
  put(a, "-lhd-", "Game\\save\\", "", 0);
  put(a, "-lh0-", "Game\\Game.Slave", "the slave", arc("the slave"));
  put(a, "-lh0-", "..\\..\\out", "x", arc("x"));
  a.push_back(0);
  REQUIRE(devices::is_lha(a));
  const auto entries = devices::read_lha(a);
  REQUIRE(entries.size() == 3);
  CHECK(entries[0].directory);
  CHECK(entries[0].path == "Game/save");
  CHECK(entries[1].path == "Game/Game.Slave");
  CHECK(std::string(entries[1].data.begin(), entries[1].data.end()) == "the slave");
  CHECK(entries[1].date == "1992-03-04 12:30:10");
  CHECK_FALSE(entries[1].cut_short);
  CHECK_FALSE(entries[1].bad_sum);
  CHECK(entries[2].path == "out"); // not above the top
}

TEST_CASE("LHA: a damaged file is marked, and those round it are read", "[lha]") {
  Bytes a;
  put(a, "-lh0-", "one", "first", arc("first"));
  put(a, "-lh0-", "two", "second", 0x1234);
  put(a, "-lh0-", "three", "the third", arc("the third"));
  auto entries = devices::read_lha(a);
  REQUIRE(entries.size() == 3);
  CHECK_FALSE(entries[0].bad_sum);
  CHECK(entries[1].bad_sum);
  CHECK_FALSE(entries[2].bad_sum);

  a.resize(a.size() - 4);
  entries = devices::read_lha(a);
  REQUIRE(entries.size() == 3);
  CHECK(entries[2].cut_short);
  CHECK(entries[2].data.size() == 5);
}

TEST_CASE("LHA: other files aren't taken for one", "[lha]") {
  CHECK_FALSE(devices::is_lha(Bytes(10, '-')));
  CHECK_FALSE(devices::is_lha(Bytes(100, 0)));
  CHECK(devices::read_lha(Bytes(100, 0)).empty());
  CHECK(devices::archive_path("/a/./b//../c\\d") == "a/b/c/d");
}
