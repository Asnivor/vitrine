// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/exelmemoire/exelmemoire_image.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("An Exelmemoire's copy by CRAMDISK is its records, last one first and back to front", "[exelmemoire]") {
  std::vector<std::uint8_t> memory(kExelmemoireVolume);
  for (std::size_t i = 0; i < memory.size(); ++i) {
    memory[i] = static_cast<std::uint8_t>(i ^ (i >> 8));
  }
  memory[0] = 0x8C;
  std::vector<std::uint8_t> file{0xFD, 0x00, 0x00, 0x40, 0x01, 0x00};
  file.resize(512);
  for (std::size_t end = memory.size(); end > 0; end -= 256) {
    file.insert(file.end(), {0x01, 0x00});
    for (std::size_t i = 1; i <= 256; ++i) {
      file.push_back(memory[end - i]);
    }
  }
  file.resize(17408);
  CHECK(exelmemoire_contents(file) == memory);
  CHECK(exelmemoire_wants_basic(file));
}

TEST_CASE("An Exelmemoire's program without a start gets one", "[exelmemoire]") {
  const std::vector<std::uint8_t> marked{0xAA, 0x8C, 0x90, 0x00}, branch{0x8C, 0x90, 0x00}, bare{0x06, 0x52};
  CHECK(exelmemoire_contents(marked) == marked);
  CHECK_FALSE(exelmemoire_wants_basic(marked));
  CHECK(exelmemoire_wants_basic(branch));
  const auto placed = exelmemoire_contents(bare);
  REQUIRE(placed.size() == 18);
  CHECK(placed[0] == 0xAA);
  CHECK(placed[16] == 0x06);
  CHECK_FALSE(exelmemoire_wants_basic(bare));
  CHECK_FALSE(exelmemoire_wants_basic({}));
}
