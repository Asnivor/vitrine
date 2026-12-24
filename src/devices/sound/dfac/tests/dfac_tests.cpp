// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/dfac/dfac.h"

#include <catch2/catch_test_macros.hpp>

namespace {

void send(vitrine::devices::Dfac& chip, int value) {
  for (int bit = 0; bit < 8; ++bit) {
    const bool data = ((value >> bit) & 1) != 0;
    chip.set_lines(false, data, false);
    chip.set_lines(true, data, false);
  }
  chip.set_lines(false, false, true);
  chip.set_lines(false, false, false);
}

} // namespace

TEST_CASE("The DFAC takes its volume a bit at a time", "[dfac]") {
  vitrine::devices::Dfac chip;
  CHECK(chip.apply(1000) == 0);
  send(chip, 0xe2);
  CHECK(chip.settings() == 0xe2);
  CHECK(chip.apply(-1000) == -1000);
  send(chip, 0xa2); // -6 dB
  CHECK(chip.apply(1000) == 501);
  send(chip, 0x02);
  CHECK(chip.apply(1000) == 0);
  send(chip, 0xe0); // the playback path off
  CHECK(chip.apply(1000) == 0);
}
