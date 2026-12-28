// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/n163/n163.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::N163;

TEST_CASE("N163: its RAM and one voice", "[n163]") {
  N163 chip;
  chip.reset();
  chip.write_address(0x80); // and on by itself
  for (int byte = 0; byte < 4; ++byte) {
    chip.write_data(byte < 2 ? 0xFF : 0x00); // a square of eight samples
  }
  chip.write_address(0x80);
  CHECK(chip.read_data() == 0xFF);
  chip.write_address(0xF8);
  // 1/8 of a sample a turn, a wave of 8 samples, from 0 on, as loud as it goes, one voice
  for (const std::uint8_t value : {0x00, 0x00, 0x20, 0x00, 0xF8, 0x00, 0x00, 0x0F}) {
    chip.write_data(value);
  }
  int rises = 0;
  bool before = true;
  for (int cycle = 0; cycle < 15 * 64 * 10; ++cycle) {
    chip.tick();
    const bool high = chip.level() > 0;
    rises += high && !before ? 1 : 0;
    before = high;
  }
  CHECK(rises >= 9);
  CHECK(rises <= 11); // with the one at the start
  chip.enable(false);
  for (int cycle = 0; cycle < 15; ++cycle) {
    chip.tick();
  }
  CHECK(chip.level() == 0);
}
