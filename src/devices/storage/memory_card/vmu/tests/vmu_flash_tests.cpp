// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/vmu/vmu_flash.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes game() {
  Bytes data(1100, 0x11);
  data[0] = 0x21;
  std::ranges::copy(std::string("GAME            "), data.begin() + 0x200);
  data[0x240] = 2;
  data[0x241] = 0;
  return data;
}
void turn(std::span<std::uint8_t> data) {
  for (std::size_t at = 0; at + 4 <= data.size(); at += 4) {
    std::ranges::reverse(data.subspan(at, 4));
  }
}

} // namespace

TEST_CASE("VMU flash: an empty one", "[vmu_flash]") {
  const Bytes flash = blank_vmu_flash();
  CHECK(vmu_file(flash, flash.size()) == VmuFile::Flash);
  CHECK(vmu_file(std::span(flash).first(0x1800), flash.size()) == VmuFile::None); // the rest has to be seen
  const std::size_t table = 254 * 512;
  int free = 0;
  for (std::size_t block = 0; block < 200; ++block) {
    free += flash[table + block * 2] == 0xFC && flash[table + block * 2 + 1] == 0xFF ? 1 : 0;
  }
  CHECK(free == 200);
  CHECK(flash[table + 253 * 2] == 252); // the directory's blocks
  CHECK(flash[table + 241 * 2] == 0xFA);
}

TEST_CASE("VMU flash: a game goes to the start and into the directory", "[vmu_flash]") {
  const Bytes data = game();
  REQUIRE(vmu_file(data, data.size()) == VmuFile::Game);
  const Bytes flash = vmu_flash_with(data, "My game 2.vms");
  REQUIRE(flash.size() == kVmuFlashSize);
  CHECK(std::ranges::equal(std::span(flash).first(data.size()), data));
  const std::size_t table = 254 * 512, entry = 253 * 512;
  CHECK(flash[table] == 1);
  CHECK(flash[table + 2] == 2);
  CHECK(flash[table + 4] == 0xFA);
  CHECK(flash[entry] == 0xCC);
  CHECK(std::string(flash.begin() + entry + 4, flash.begin() + entry + 16) == "MY_GAME_2.VM");
  CHECK(flash[entry + 0x18] == 3);
  CHECK(flash[entry + 0x1A] == 1);
}

TEST_CASE("VMU flash: files that are turned round", "[vmu_flash]") {
  const Bytes plain = vmu_flash_with(game(), "X");
  Bytes turned = plain;
  turn(turned);
  CHECK(vmu_file(turned, turned.size()) == VmuFile::TurnedFlash);
  CHECK(vmu_flash_with(turned, "other") == plain);

  Bytes data = game();
  data.resize(1536);
  Bytes entry(plain.begin() + 253 * 512, plain.begin() + 253 * 512 + 32);
  entry[2] = 7; // where it was on another one
  turn(data);
  entry.insert(entry.end(), data.begin(), data.end());
  REQUIRE(vmu_file(entry, entry.size()) == VmuFile::Entry);
  CHECK(vmu_flash_with(entry, "other") == plain);
}

TEST_CASE("VMU flash: what is something else", "[vmu_flash]") {
  Bytes data = game();
  data[0x240] = 0;
  CHECK(vmu_file(data, data.size()) == VmuFile::None);
  CHECK(vmu_flash_with(data, "X").empty());
  CHECK(vmu_file(Bytes(kVmuFlashSize), kVmuFlashSize) == VmuFile::None);
  CHECK(vmu_file({}, 0) == VmuFile::None);
}
