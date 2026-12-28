// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The S-DD1: its blocks, and a stream that was coded by hand.

#include "devices/logic/sdd1/sdd1.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using vitrine::devices::Sdd1;

TEST_CASE("S-DD1: the ROM's blocks", "[sdd1]") {
  std::vector<std::uint8_t> rom(0x600000);
  rom[0x000010] = 1;
  rom[0x100010] = 2;
  rom[0x500010] = 3;
  Sdd1 chip(rom);
  CHECK(chip.read(0x008010) == 1);
  CHECK(chip.read(0x208010) == 2);
  CHECK(chip.read(0xD00010) == 2);
  chip.write_register(5, 0x85);
  CHECK(chip.read(0xD00010) == 3);
  CHECK(chip.read(0x208010) == 1); // the same as from 00h
  CHECK(chip.read(0xA08010) == 2);
}

TEST_CASE("S-DD1: packed dots come out while a channel copies", "[sdd1]") {
  std::vector<std::uint8_t> rom(0x400000);
  // A byte for each dot; then single bits for the first uses of a context, a run of two, and a run that ends with a
  // miss.
  rom[0x1234] = 0xCE;
  rom[0x1235] = 0x88;
  rom[0x1236] = 0xA0;
  Sdd1 chip(rom);
  chip.watch_dma(0x12, 0x34);
  chip.watch_dma(0x13, 0x12);
  chip.watch_dma(0x14, 0xC0);
  chip.watch_dma(0x15, 0x02);
  chip.watch_dma(0x16, 0x00);
  CHECK(chip.read(0xC01234) == 0xCE);
  chip.write_register(0, 0x02);
  chip.write_register(1, 0x02);
  CHECK(chip.read(0xC01234) == 0xAB);
  CHECK(chip.read(0xC01234) == 0x6A);
  CHECK(chip.read_register(1) == 0); // that was all
  CHECK(chip.read(0xC01234) == 0xCE);
}
