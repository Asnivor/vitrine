// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/upd7752/upd7752.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("External speech messages terminate at a zero frame count", "[upd7752][pc6001]") {
  vitrine::devices::Upd7752 chip;
  CHECK(chip.read(0) == 0);
  chip.write(3, 0xFE);
  CHECK(chip.read(0) == 0x60);
  chip.write(0, 0x10);
  chip.write(0, 0);
  chip.write(0, 0);
  CHECK(chip.read(0) == 0xE0);
  chip.write(0, 0);
  CHECK(chip.read(0) == 0);
}
