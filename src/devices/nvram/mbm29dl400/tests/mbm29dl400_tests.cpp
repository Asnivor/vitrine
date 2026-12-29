// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/mbm29dl400/mbm29dl400.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine;
using devices::Mbm29dl400;

TEST_CASE("MBM29DL400: programs, erases a sector, and says who it is", "[mbm29dl400]") {
  std::vector<std::uint8_t> data(Mbm29dl400::kSize, 0xFF);
  Mbm29dl400 chip;
  chip.set_data(data);
  chip.power_on();
  const auto command = [&](std::uint8_t value) {
    chip.write(0xAAA, 0xAA);
    chip.write(0x555, 0x55);
    chip.write(0xAAA, value);
  };
  chip.write(0x6C000, 0x12); // without the key nothing happens
  CHECK(chip.read(0x6C000, false) == 0xFF);
  for (const std::uint32_t address : {0x6BFFFU, 0x6C000U, 0x6DFFFU, 0x6E000U}) {
    command(0xA0);
    chip.write(address, 0x12);
    CHECK(chip.read(address, false) == 0x12);
  }
  command(0x80);
  chip.write(0xAAA, 0xAA);
  chip.write(0x555, 0x55);
  chip.write(0x6C123, 0x30);
  CHECK(data[0x6BFFF] == 0x12);
  CHECK(data[0x6C000] == 0xFF);
  CHECK(data[0x6DFFF] == 0xFF);
  CHECK(data[0x6E000] == 0x12);
  command(0x90);
  CHECK(chip.answers());
  CHECK(chip.read(0, false) == 0x04);
  CHECK(chip.read(2, false) == 0x0C);
  CHECK(chip.read(3, true) == 0x22);
  chip.write(0, 0xF0);
  CHECK_FALSE(chip.answers());
}
