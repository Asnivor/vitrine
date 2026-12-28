// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ez80f92/ez80f92.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Ez80F92;

namespace {

constexpr std::int64_t kClock = 18'432'000;

void pass(Ez80F92& chip, int clocks) {
  for (; clocks > 100; clocks -= 7) {
    chip.advance(7);
  }
  for (; clocks > 0; --clocks) {
    chip.advance(1);
  }
}

} // namespace

TEST_CASE("the eZ80F92's timers count down once or for ever", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.write(0x81, 2);
  chip.write(0x82, 0);
  chip.write(0x80, 0x43); // once, with its interrupt, a quarter of the clock
  pass(chip, 3);
  CHECK(chip.read(0x81) == 2);
  pass(chip, 1);
  CHECK(chip.read(0x81) == 1);
  pass(chip, 4);
  CHECK(chip.read(0x81) == 0);
  pass(chip, 4);
  CHECK(chip.interrupt() == -1);
  pass(chip, 1);
  CHECK(chip.interrupt() == 0x0A);
  CHECK(chip.read(0x80) == 0xC0); // it has stopped
  CHECK(chip.interrupt() == -1);

  chip.write(0x84, 0x10);
  chip.write(0x85, 0x27); // 10,000
  chip.write(0x83, 0x5F); // for ever, a 256th of the clock
  int count = 0;
  for (int i = 0; i < 10 * 2'560'000 + 5; ++i) {
    chip.advance(1);
    if (chip.interrupt() == 0x0C) {
      ++count;
      (void)chip.read(0x83);
    }
  }
  CHECK(count == 10);
}

TEST_CASE("the eZ80F92's ports ask for interrupts in their modes", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.set_pins(Ez80F92::kPortB, 0);
  // Pin 1 of port B on a rising edge, as the Agon has the picture's sync.
  chip.write(0x9A, 0x02);
  chip.write(0x9C, 0x02);
  chip.write(0x9D, 0x02);
  CHECK(chip.interrupt() == -1);
  chip.set_pin(Ez80F92::kPortB, 1, true);
  CHECK(chip.interrupt() == 0x32);
  CHECK((chip.read(0x9A) & 2) == 2);
  chip.write(0x9A, 0x02);
  CHECK(chip.interrupt() == -1);
  chip.set_pin(Ez80F92::kPortB, 1, false);
  CHECK(chip.interrupt() == -1);

  // Pin 6 of port C while it is low.
  chip.set_pins(Ez80F92::kPortC, 0x40);
  chip.write(0x9F, 0xBF);
  chip.write(0xA0, 0x40);
  chip.write(0xA1, 0x40);
  CHECK(chip.interrupt() == -1);
  chip.set_pin(Ez80F92::kPortC, 6, false);
  CHECK(chip.interrupt() == 0x4C);
  chip.set_pin(Ez80F92::kPortC, 6, true);
  CHECK(chip.interrupt() == -1);

  // An output reads back what is written.
  chip.write(0xA3, 0x0F);
  chip.write(0xA2, 0xA5);
  CHECK((chip.read(0xA2) & 0xF0) == 0xA0);
  CHECK(chip.driven(Ez80F92::kPortD) == 0xF0);
}

TEST_CASE("the eZ80F92's serial ports send and receive at their rate", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.write(0xC3, 0x80);
  CHECK(chip.read(0xC0) == 2);
  chip.write(0xC0, 1); // 1,152,000 baud
  chip.write(0xC3, 0x03);
  chip.write(0xC2, 0x07);
  chip.write(0xC1, 0x01);
  CHECK(chip.character_clocks(0) == 160);
  chip.write(0xC0, 0x41);
  std::uint8_t value = 0;
  pass(chip, 150);
  CHECK_FALSE(chip.take_sent(0, value));
  pass(chip, 20);
  REQUIRE(chip.take_sent(0, value));
  CHECK(value == 0x41);

  CHECK(chip.interrupt() == -1);
  chip.receive(0, 0x7E);
  CHECK(chip.interrupt() == 0x18);
  CHECK(chip.read(0xC0) == 0x7E);
  CHECK(chip.interrupt() == -1);

  chip.set_clear_to_send(0, true);
  CHECK((chip.read(0xC6) & 0x10) != 0);
  CHECK((chip.read(0xA2) & 0x08) == 0);
}

TEST_CASE("the eZ80F92's SPI master sends a byte for the one it gets", "[ez80f92]") {
  Ez80F92 chip(kClock);
  std::uint8_t value = 0;
  chip.write(0xBC, 0x40); // off: nothing goes
  CHECK_FALSE(chip.take_spi(value));
  chip.write(0xB8, 3);
  chip.write(0xBA, 0x30);
  chip.write(0xBC, 0x40);
  REQUIRE(chip.take_spi(value));
  CHECK(value == 0x40);
  chip.answer_spi(0x5A);
  pass(chip, 47);
  CHECK((chip.read(0xBB) & 0x80) == 0);
  pass(chip, 1);
  CHECK((chip.read(0xBB) & 0x80) != 0);
  CHECK(chip.read(0xBC) == 0x5A);
}

TEST_CASE("the eZ80F92's watchdog resets the chip unless it is told that all is well", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.write(0x93, 0x83); // 2^18 of the processor's clocks
  pass(chip, 200'000);
  chip.write(0x94, 0xA5);
  chip.write(0x94, 0x5A);
  pass(chip, 200'000);
  CHECK(chip.take_watchdog() == Ez80F92::Watchdog::kNothing);
  pass(chip, 63'000);
  CHECK(chip.take_watchdog() == Ez80F92::Watchdog::kReset);
  chip.reset(true);
  CHECK(chip.read(0x93) == 0x20);
}

TEST_CASE("the eZ80F92 reset leaves timers, ports, SPI and I2C in their idle states", "[ez80f92]") {
  Ez80F92 chip(kClock);

  CHECK(chip.read(0x80) == 0x00);
  CHECK(chip.read(0x81) == 0x00);
  CHECK(chip.read(0x82) == 0x00);
  CHECK(chip.read(0x93) == 0x00);
  CHECK(chip.read(0x9B) == 0xFF);
  CHECK(chip.read(0xBA) == 0x04);
  CHECK(chip.read(0xBB) == 0x00);
  CHECK(chip.read(0xBC) == 0x00);
  CHECK(chip.read(0xCC) == 0xF8);
  CHECK(chip.interrupt() == -1);
}

TEST_CASE("the eZ80F92 timer reload starts a 16-bit count and latches its high byte", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.write(0x81, 0x34);
  chip.write(0x82, 0x12);
  chip.write(0x80, 0x03); // enabled and restart: reload = 0x1234

  CHECK(chip.read(0x81) == 0x34);
  CHECK(chip.read(0x82) == 0x12);
  CHECK(chip.read(0x81) == 0x34);
}

TEST_CASE("the eZ80F92 SPI transfer stays alike after a mid-transfer savestate", "[ez80f92]") {
  Ez80F92 first(kClock);
  first.write(0xB8, 3);
  first.write(0xBA, 0x30);
  first.write(0xBC, 0x40);
  first.answer_spi(0x5A);
  pass(first, 20);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);

  Ez80F92 second(kClock);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);
  second.answer_spi(0x5A);

  pass(first, 28);
  pass(second, 28);
  CHECK((first.read(0xBB) & 0x80) != 0);
  CHECK((second.read(0xBB) & 0x80) != 0);
  CHECK(first.read(0xBC) == 0x5A);
  CHECK(second.read(0xBC) == 0x5A);
}

TEST_CASE("the eZ80F92 port C interrupt requests while a pin is low", "[ez80f92]") {
  Ez80F92 chip(kClock);
  chip.set_pins(Ez80F92::kPortC, 0x40);
  chip.write(0x9F, 0xBF); // pin 6 is an input
  chip.write(0xA0, 0x40); // alternate 1 selects its special mode
  chip.write(0xA1, 0x40); // alternate 2 selects level, not edge, operation

  chip.set_pin(Ez80F92::kPortC, 6, false);
  CHECK(chip.interrupt() == 0x4C);
  chip.set_pin(Ez80F92::kPortC, 6, true);
  CHECK(chip.interrupt() == -1);
}
