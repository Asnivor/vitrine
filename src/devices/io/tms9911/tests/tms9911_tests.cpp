// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9911/tms9911.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Tms9911;

namespace {

void load(Tms9911& chip, std::uint16_t value) {
  for (int bit = 0; bit < 16; ++bit) {
    chip.write(bit, (value >> bit & 1) != 0);
  }
}

} // namespace

TEST_CASE("TMS9911: a channel counts up to its last address", "[tms9911]") {
  Tms9911 chip;
  chip.write(31, true);
  chip.write(25, true); // channel 1
  chip.write(19, false);
  load(chip, 0x1003);
  chip.write(16, true);
  load(chip, 0x1000);
  CHECK_FALSE(chip.request(1).has_value());
  chip.write(17, true);
  CHECK_FALSE(chip.request(0).has_value());
  for (std::uint16_t address = 0x1000; address < 0x1003; ++address) {
    const auto transfer = chip.request(1);
    REQUIRE(transfer.has_value());
    CHECK(transfer->address == address);
    CHECK_FALSE(transfer->from_memory);
  }
  CHECK_FALSE(chip.request(1).has_value());
  CHECK(chip.read(21));
  CHECK_FALSE(chip.interrupt());
  chip.write(22, true);
  CHECK(chip.interrupt());
  chip.write(21, false);
  CHECK_FALSE(chip.interrupt());
}
