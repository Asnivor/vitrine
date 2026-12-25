// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6852/mc6852.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Mc6852;

namespace {

constexpr std::uint8_t kEightBitsOneByte = 0x1C;

int next_byte(Mc6852& chip) {
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    value |= chip.clock_transmitter() ? 1 << bit : 0;
  }
  return value;
}

// Register 2 set, the receiver held in reset and the transmitter running, its queue chosen.
void start_transmitter(Mc6852& chip, std::uint8_t second) {
  chip.reset();
  chip.write(false, 0x03);
  chip.write(true, second);
  chip.write(false, 0xC1);
}

} // namespace

TEST_CASE("MC6852: bytes go out lowest bit first, then marks", "[mc6852]") {
  Mc6852 chip;
  start_transmitter(chip, kEightBitsOneByte);
  chip.write(true, 0xA5);
  chip.write(true, 0x01);
  CHECK(next_byte(chip) == 0xA5);
  CHECK(next_byte(chip) == 0x01);
  CHECK(next_byte(chip) == 0xFF);
}

TEST_CASE("MC6852: the status says when there is room", "[mc6852]") {
  Mc6852 chip;
  start_transmitter(chip, 0x18); // room for two bytes
  CHECK((chip.status() & 0x02) != 0);
  chip.write(true, 1);
  CHECK((chip.status() & 0x02) != 0);
  chip.write(true, 2);
  CHECK((chip.status() & 0x02) == 0);
  CHECK(next_byte(chip) == 1);
  CHECK((chip.status() & 0x02) != 0);
}

TEST_CASE("MC6852: an underflow sends the sync code and says so", "[mc6852]") {
  Mc6852 chip;
  start_transmitter(chip, 0x5C);
  chip.write(false, 0x81);
  chip.write(true, 0x16);
  CHECK(next_byte(chip) == 0x16);
  CHECK((chip.status() & 0x10) != 0);
  chip.write(false, 0x41);
  chip.write(true, 0x08);
  CHECK((chip.status() & 0x10) == 0);
}

TEST_CASE("MC6852: it interrupts for room when told to", "[mc6852]") {
  Mc6852 chip;
  start_transmitter(chip, kEightBitsOneByte);
  CHECK_FALSE(chip.interrupt());
  chip.write(false, 0xD1);
  CHECK(chip.interrupt());
  chip.write(true, 0);
  chip.write(true, 0);
  chip.write(true, 0);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("MC6852: the receiver waits for its sync character", "[mc6852]") {
  Mc6852 chip;
  chip.reset();
  chip.write(false, 0x03);
  chip.write(true, kEightBitsOneByte);
  chip.write(false, 0x82);
  chip.write(true, 0x16);
  for (const int value : {0x55, 0x16, 0x42}) {
    for (int bit = 0; bit < 8; ++bit) {
      chip.clock_receiver((value >> bit & 1) != 0);
    }
  }
  CHECK((chip.status() & 0x01) != 0);
  CHECK(chip.read(true) == 0x42);
  CHECK((chip.status() & 0x01) == 0);
}
