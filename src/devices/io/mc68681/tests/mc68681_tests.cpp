// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc68681/mc68681.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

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

TEST_CASE("MC68681: in local loop-back a channel hears itself, with its receiver off, and the line hears nothing",
          "[mc68681]") {
  Mc68681 chip(kHz);
  set_up(chip);
  chip.write(Mc68681::kCommand, 0x12);
  chip.write(Mc68681::kMode, 0x13);
  chip.write(Mc68681::kMode, 0x87);
  chip.write(Mc68681::kData, 0x41);
  chip.receive(Mc68681::kChannelA, 0x55);
  CHECK_FALSE(chip.can_receive(Mc68681::kChannelA));
  chip.run_to(kHz * 10 / 300);
  CHECK(chip.take_sent(Mc68681::kChannelA) == -1);
  CHECK((chip.read(Mc68681::kStatus) & Mc68681::kReceiveReady) != 0);
  CHECK(chip.read(Mc68681::kData) == 0x41);
  CHECK((chip.read(Mc68681::kStatus) & Mc68681::kReceiveReady) == 0);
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

TEST_CASE("MC68681: reset clears channels, interrupts, pins and output bits", "[mc68681]") {
  Mc68681 chip(kHz);
  set_up(chip);
  chip.receive(Mc68681::kChannelA, 0x31);
  chip.write(Mc68681::kInterrupt, Mc68681::kReceivedA);
  chip.write(Mc68681::kVector, 0x44);
  chip.write(Mc68681::kStartCounter, 0x0F);

  chip.reset();

  // Reset's public state is receiver off, sender off, no held bytes, no interrupt, and the reset vector 0x0F.
  CHECK(chip.read(Mc68681::kStatus) == 0x00);
  CHECK(chip.read(Mc68681::kInterrupt) == 0x00);
  CHECK(chip.irq() == false);
  CHECK(chip.vector() == 0x0F);
  CHECK(chip.outputs() == 0xFF);
  CHECK(chip.read(Mc68681::kMode) == 0x00);
  CHECK(chip.can_receive(Mc68681::kChannelA) == false);
}

TEST_CASE("MC68681: channel B uses the second register block", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.write(Mc68681::kSecondChannel + Mc68681::kCommand, 0x05); // receiver enable
  chip.write(Mc68681::kInterrupt, Mc68681::kReceivedB);
  chip.receive(Mc68681::kChannelB, 0x42);

  CHECK((chip.read(Mc68681::kSecondChannel + Mc68681::kStatus) & Mc68681::kReceiveReady) != 0);
  CHECK(chip.irq());
  CHECK((chip.read(Mc68681::kInterrupt) & Mc68681::kReceivedB) != 0);
  CHECK(chip.read(Mc68681::kSecondChannel + Mc68681::kData) == 0x42);
  CHECK(!chip.irq());
}

TEST_CASE("MC68681: reset mode pointer selects MR1 then MR2", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.write(Mc68681::kCommand, 0x10); // reset mode pointer
  chip.write(Mc68681::kMode, 0x13);    // MR1
  chip.write(Mc68681::kMode, 0x07);    // MR2
  chip.write(Mc68681::kCommand, 0x10); // reset mode pointer

  // The pointer reset makes the following reads return MR1 and MR2 in that order.
  CHECK(chip.read(Mc68681::kMode) == 0x13);
  CHECK(chip.read(Mc68681::kMode) == 0x07);
}

TEST_CASE("MC68681: timer preset makes a four-count square-wave period", "[mc68681]") {
  Mc68681 chip(kHz);
  chip.write(Mc68681::kInputChange, 0x70); // timer mode, the crystal's sixteenth
  chip.write(Mc68681::kCounterHigh, 0x00);
  chip.write(Mc68681::kCounterLow, 0x02); // preset 2, square-wave period 4
  chip.write(Mc68681::kInterrupt, Mc68681::kCounterReady);
  chip.write(Mc68681::kStartCounter, 0x00);

  chip.run_to(63);
  CHECK(chip.irq() == false);
  chip.run_to(64);
  CHECK(chip.irq()); // 4 counts at 16 clocks each complete the period
  CHECK(chip.read(Mc68681::kCounterHigh) == 0x00);
  CHECK(chip.read(Mc68681::kCounterLow) == 0x00);
  CHECK(chip.read(Mc68681::kStopCounter) == 0xFF);
  CHECK(chip.irq() == false);
}

TEST_CASE("MC68681: state restore continues a character part way through sending", "[mc68681]") {
  Mc68681 chip(kHz);
  set_up(chip);
  chip.write(Mc68681::kData, 0x41);
  chip.run_to(kHz * 5 / 300);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  chip.sync_state(writer);

  Mc68681 other(kHz);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.sync_state(reader);

  for (Mc68681* each : {&chip, &other}) {
    each->run_to(kHz * 10 / 300);
    CHECK(each->take_sent(Mc68681::kChannelA) == 0x41);
  }
  CHECK(chip.read(Mc68681::kStatus) == other.read(Mc68681::kStatus));
}
