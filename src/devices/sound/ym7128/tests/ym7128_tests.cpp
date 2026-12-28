// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym7128/ym7128.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Ym7128;

namespace {

void send(Ym7128& chip, unsigned value, bool word) {
  chip.set_pins(false, false, word);
  for (int bit = 7; bit >= 0; --bit) {
    const bool data = (value >> bit & 1) != 0;
    chip.set_pins(data, false, word);
    chip.set_pins(data, true, word);
  }
}
void set(Ym7128& chip, unsigned index, unsigned value) {
  send(chip, index, false);
  send(chip, value, true);
  chip.set_pins(false, false, false);
}

} // namespace

TEST_CASE("YM7128: a tap is late and has its own level for each side", "[ym7128]") {
  Ym7128 chip;
  set(chip, 0, 0x1F);  // the first tap, to the left
  set(chip, 8, 0x3C);  // and to the right 6 dB lower and turned over
  set(chip, 16, 0x1F); // in
  set(chip, 18, 0x1F); // out
  set(chip, 19, 0x1F);
  set(chip, 23, 2); // 154 samples later
  CHECK(chip.step(10'000)[0] == 0);
  for (int sample = 1; sample < 154; ++sample)
    REQUIRE(chip.step(0)[0] == 0);
  const auto out = chip.step(0);
  CHECK(out[0] == 10'000);
  CHECK(out[1] < -4'900);
  CHECK(out[1] > -5'100);
  CHECK(chip.step(0)[0] == 0);
}

TEST_CASE("YM7128: the last tap goes back in", "[ym7128]") {
  Ym7128 chip;
  set(chip, 0, 0x1F);
  set(chip, 16, 0x1F);
  set(chip, 17, 0x1F);
  set(chip, 18, 0x1F);
  set(chip, 20, 0x10); // half of it
  set(chip, 22, 1);    // after 77
  chip.step(8'000);
  for (int sample = 1; sample < 77; ++sample)
    REQUIRE(chip.step(0)[0] == 0);
  CHECK(chip.step(0)[0] == 4'000);
}
