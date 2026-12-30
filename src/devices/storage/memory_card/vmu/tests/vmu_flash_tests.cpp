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

TEST_CASE("VMU flash: saved data goes to the end, from the top down", "[vmu_flash]") {
  Bytes data(0x80 + 0x200 + 700, 0);
  std::ranges::copy(std::string("SAVED GAME      "), data.begin());
  data[0x40] = 1; // picture
  data[0x48] = 700 & 0xFF;
  data[0x49] = 700 >> 8;
  for (std::size_t at = 0x280; at < data.size(); ++at) {
    data[at] = static_cast<std::uint8_t>(at * 7);
  }
  // CRC-16 (1021, from 0), with zeros where it goes
  unsigned sum = 0;
  for (const std::uint8_t byte : data) {
    sum ^= static_cast<unsigned>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      sum = (sum << 1 ^ ((sum & 0x8000) != 0 ? 0x1021U : 0U)) & 0xFFFF;
    }
  }
  CHECK(vmu_file(data, data.size()) == VmuFile::None); // its sum isn't in it yet
  data[0x46] = static_cast<std::uint8_t>(sum & 0xFF);
  data[0x47] = static_cast<std::uint8_t>(sum >> 8);
  data.resize(3 * 512); // files are whole blocks
  REQUIRE(vmu_file(data, data.size()) == VmuFile::Data);

  const Bytes flash = vmu_flash_with(data, "SAVE.vms");
  REQUIRE(flash.size() == kVmuFlashSize);
  for (std::size_t block = 0; block < 3; ++block) {
    CHECK(std::ranges::equal(std::span(flash).subspan((199 - block) * 512, 512), std::span(data).subspan(block * 512, 512)));
  }
  const std::size_t table = 254 * 512, entry = 253 * 512;
  CHECK(flash[table + 199 * 2] == 198);
  CHECK(flash[table + 197 * 2] == 0xFA);
  CHECK(flash[entry] == 0x33);
  CHECK(flash[entry + 2] == 199);
  CHECK(flash[entry + 0x18] == 3);
  CHECK(flash[entry + 0x1A] == 0); // the header is in its first block
}
