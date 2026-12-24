// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8256/i8256.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::I8256;

namespace {

// An 8086's vectors, the pin's interrupt, a 2 MHz clock and 1200 baud: as the Philips :YES sets it.
void start(I8256& chip) {
  chip.reset();
  chip.write(I8256::kCommand1, 0x06);
  chip.write(I8256::kCommand2, 0x27);
  chip.write(I8256::kCommand3, 0xE1);
  chip.write(I8256::kMode, 0x13);
  chip.write(I8256::kPort1Control, 0x42);
  chip.write(I8256::kPort1, 0xFF);
}
constexpr int kCount = 128; // clocks

} // namespace

TEST_CASE("8256: a timer interrupts as it reaches 0", "[i8256]") {
  I8256 chip;
  start(chip);
  chip.write(I8256::kTimer1, 16);
  chip.write(I8256::kInterruptEnable, 1 << I8256::kLevelTimer1);
  CHECK(chip.next_event() == 16 * kCount);
  chip.run_to(16 * kCount - 1);
  CHECK_FALSE(chip.interrupt());
  chip.run_to(16 * kCount);
  REQUIRE(chip.interrupt());
  CHECK((chip.read(I8256::kStatus) & 0x80) != 0);
  CHECK(chip.acknowledge() == 0x40);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read(I8256::kTimer1) == 0);
}

TEST_CASE("8256: timer 3 counts its pin, and pin 7 interrupts as it rises", "[i8256]") {
  I8256 chip;
  start(chip);
  chip.set_port1_input(0x00);
  chip.write(I8256::kInterruptEnable, 1 << I8256::kLevelTimer3 | 1 << I8256::kLevelTimer2);
  chip.write(I8256::kTimer1 + 2, 1);
  chip.run_to(1000 * kCount);
  CHECK_FALSE(chip.interrupt());
  chip.set_port1_input(0x08);
  chip.set_port1_input(0x88);
  REQUIRE(chip.interrupt());
  CHECK(chip.acknowledge() == 0x41);
  CHECK(chip.acknowledge() == 0x43);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read(I8256::kPort1) == (0x42 | 0x88));
}

TEST_CASE("8256: nesting holds back the levels that are no more urgent", "[i8256]") {
  I8256 chip;
  start(chip);
  chip.write(I8256::kCommand3, 0x90);
  chip.write(I8256::kInterruptEnable, 0x1F);
  chip.receive('A');
  REQUIRE(chip.acknowledge() == 0x44);
  CHECK(chip.read(I8256::kData) == 'A');
  chip.receive('B');
  CHECK_FALSE(chip.interrupt());
  chip.set_external_interrupt(true);
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0x42);
  chip.write(I8256::kCommand3, 0x88);
  chip.write(I8256::kCommand3, 0x88);
  CHECK(chip.interrupt());
}

TEST_CASE("8256: a character takes its bits' time to go out", "[i8256]") {
  I8256 chip;
  start(chip);
  const auto bit = chip.clocks_per_bit();
  CHECK(bit == 2 * 1'024'000 / 1200);
  chip.write(I8256::kData, 'x');
  chip.write(I8256::kData, 'y');
  CHECK((chip.read(I8256::kStatus) & 0x30) == 0);
  chip.run_to(bit * 10);
  CHECK(chip.take_sent() == 'x');
  CHECK(chip.take_sent() == -1);
  CHECK((chip.read(I8256::kStatus) & 0x30) == 0x20);
  chip.run_to(bit * 20);
  CHECK(chip.take_sent() == 'y');
  CHECK((chip.read(I8256::kStatus) & 0x30) == 0x30);
}
