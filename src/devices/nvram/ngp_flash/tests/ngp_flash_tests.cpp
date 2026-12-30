// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/ngp_flash/ngp_flash.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::NgpFlash;

struct Chip : NgpFlash {
  explicit Chip(std::size_t size) : data(size, 0) { set_data(data); }
  void key(std::uint8_t command) {
    write(0x5555, 0xAA);
    write(0x2AAA, 0x55);
    write(0x5555, command);
  }
  void key_twice(std::uint8_t command) {
    key(command);
    write(0x5555, 0xAA);
    write(0x2AAA, 0x55);
  }
  [[nodiscard]] std::size_t erased() const {
    return static_cast<std::size_t>(std::count(data.begin(), data.end(), std::uint8_t{0xFF}));
  }
  std::vector<std::uint8_t> data;
};

} // namespace

TEST_CASE("Neo Geo Pocket flash: it says who it is", "[ngp_flash]") {
  Chip chip(NgpFlash::kMiddle);
  chip.key(0x90);
  CHECK(chip.read(0) == 0x98);
  CHECK(chip.read(1) == 0x2C);
  CHECK(chip.read(0xFC001) == 0x2C);
  chip.write(0, 0xF0);
  CHECK(chip.read(0) == 0);
}

TEST_CASE("Neo Geo Pocket flash: erase, then program", "[ngp_flash]") {
  Chip chip(NgpFlash::kSmallest);
  chip.key_twice(0x80);
  chip.write(0x7A000, 0x30); // the third of the last sector's parts
  CHECK(chip.read(0) == 0xFF);
  CHECK(chip.read(0) == 0);
  CHECK(chip.erased() == 0x2000);
  CHECK(chip.data[0x7A000] == 0xFF);
  CHECK(chip.data[0x7BFFF] == 0xFF);
  chip.key(0xA0);
  chip.write(0x7A010, 0x5A);
  CHECK(chip.read(0x7A010) == 0x5A);
  chip.key(0xA0);
  chip.write(0x7A010, 0xF0); // only to nought
  CHECK(chip.read(0x7A010) == 0x50);
  chip.key_twice(0x80);
  chip.write(0x12345, 0x30);
  CHECK(chip.read(0) == 0xFF);
  CHECK(chip.erased() == 0x2000 - 1 + 0x10000);
  CHECK(chip.data[0x10000] == 0xFF);
}

TEST_CASE("Neo Geo Pocket flash: a locked sector stays as it is", "[ngp_flash]") {
  Chip chip(NgpFlash::kSmallest);
  chip.key_twice(0x9A);
  chip.write(0x20000, 0x9A);
  chip.key_twice(0x80);
  chip.write(0x5555, 0x10);
  CHECK(chip.erased() == NgpFlash::kSmallest - 0x10000);
}
