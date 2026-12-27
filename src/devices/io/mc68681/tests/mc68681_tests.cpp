// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc68681/mc68681.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Mc68681;

namespace {

constexpr std::int64_t kHz = 3'686'400; // the machine's clock the same as the crystal, for round numbers

// Channel A at 300 baud, 8 bits, no parity, both ways on.
void set_up(Mc68681& chip) {
  chip.write(Mc68681::kCommand, 0x10); // the mode pointer
  chip.write(Mc68681::kMode, 0x13);
  chip.write(Mc68681::kMode, 0x07);
  chip.write(Mc68681::kStatus, 0x44);
  chip.write(Mc68681::kCommand, 0x05);
}

} // namespace

TEST_CASE("MC68681: a character is sent in ten bits' time", "[mc68681]") {
  Mc68681 chip(kHz);
  set_up(chip);
  CHECK(chip.read(Mc68681::kStatus) == 0x0C); // ready and empty
  chip.write(Mc68681::kData, 0x41);
  CHECK(chip.read(Mc68681::kStatus) == 0x04); // the holding register is free again, the shift register isn't
  chip.write(Mc68681::kData, 0x42);
  CHECK(chip.read(Mc68681::kStatus) == 0x00);
  chip.run_to(kHz * 10 / 300 - 1);
  CHECK(chip.take_sent(Mc68681::kChannelA) == -1);
  chip.run_to(kHz * 10 / 300);
  CHECK(chip.take_sent(Mc68681::kChannelA) == 0x41);
  CHECK(chip.read(Mc68681::kStatus) == 0x04);
  chip.run_to(kHz * 20 / 300);
  CHECK(chip.take_sent(Mc68681::kChannelA) == 0x42);
  CHECK(chip.read(Mc68681::kStatus) == 0x0C);
}

TEST_CASE("MC68681: three characters wait, a fourth is lost, and the interrupt follows the mask", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.receive(Mc68681::kChannelA, 0x30); // the receiver is off
  CHECK(chip.read(Mc68681::kStatus) == 0x00);
  set_up(chip);
  CHECK(!chip.irq());
  chip.write(Mc68681::kInterrupt, Mc68681::kReceivedA);
  chip.receive(Mc68681::kChannelA, 0x31);
  CHECK(chip.irq());
  CHECK((chip.read(Mc68681::kInterrupt) & Mc68681::kReceivedA) != 0);
  chip.receive(Mc68681::kChannelA, 0x32);
  chip.receive(Mc68681::kChannelA, 0x33);
  CHECK(!chip.can_receive(Mc68681::kChannelA));
  chip.receive(Mc68681::kChannelA, 0x34);
  CHECK((chip.read(Mc68681::kStatus) & 0x13) == 0x13); // ready, full, overrun
  CHECK(chip.read(Mc68681::kData) == 0x31);
  CHECK(chip.read(Mc68681::kData) == 0x32);
  CHECK(chip.read(Mc68681::kData) == 0x33);
  CHECK(!chip.irq());
  chip.write(Mc68681::kCommand, 0x40); // the errors reset
  CHECK((chip.read(Mc68681::kStatus) & 0x13) == 0x00);
}

TEST_CASE("MC68681: the counter counts a sixteenth of the crystal down and says when it is out", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.write(Mc68681::kInputChange, 0x30); // a counter, of the crystal's sixteenth
  chip.write(Mc68681::kCounterHigh, 0x01);
  chip.write(Mc68681::kCounterLow, 0x00);
  chip.write(Mc68681::kInterrupt, Mc68681::kCounterReady);
  CHECK(chip.read(Mc68681::kStartCounter) == 0xFF);
  chip.run_to(16 * 0xFF);
  CHECK(!chip.irq());
  CHECK(chip.read(Mc68681::kCounterLow) == 0x01);
  chip.run_to(16 * 0x100);
  CHECK(chip.irq());
  chip.run_to(16 * 0x110);
  CHECK(chip.read(Mc68681::kCounterHigh) == 0xFF); // it goes on from FFFF
  CHECK(chip.read(Mc68681::kCounterLow) == 0xF0);
  CHECK(chip.read(Mc68681::kStopCounter) == 0xFF);
  CHECK(!chip.irq());
}

TEST_CASE("MC68681: the pins: outputs are the complement of the bits, an input's change is kept", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.write(Mc68681::kStartCounter, 0x0F);
  chip.write(Mc68681::kStopCounter, 0x03);
  CHECK(chip.outputs() == 0xF3);
  chip.set_input(0, false);
  CHECK(chip.read(Mc68681::kInputPort) == 0xBE);
  CHECK(chip.read(Mc68681::kInputChange) == 0x1E);
  CHECK(chip.read(Mc68681::kInputChange) == 0x0E);
}
