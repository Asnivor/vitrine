// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8155/i8155.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::I8155;

namespace {
constexpr std::uint8_t kStart = 0xC0;
constexpr std::uint8_t kStop = 0x40;
constexpr std::uint8_t kStopAtEnd = 0x80;

void set_timer(I8155& chip, int length, int mode, std::int64_t now) {
  chip.write(I8155::kTimerLow, static_cast<std::uint8_t>(length & 0xFF), now);
  chip.write(I8155::kTimerHigh, static_cast<std::uint8_t>((length >> 8) | (mode << 6)), now);
}
} // namespace

TEST_CASE("8155: a port drives its latch only as an output", "[i8155]") {
  I8155 chip;
  chip.reset(0);
  chip.write(I8155::kPortA, 0x12, 0);
  CHECK(chip.port_a() == 0xFF);
  CHECK(chip.read(I8155::kPortA, 0, {0x34, 0x56, 0x07}) == 0x34);
  chip.write(I8155::kCommand, 0x01, 0);
  CHECK(chip.port_a() == 0x12);
  CHECK(chip.read(I8155::kPortA, 0, {0x34, 0x56, 0x07}) == 0x12);
  CHECK(chip.read(I8155::kPortB, 0, {0x34, 0x56, 0x07}) == 0x56);
  CHECK(chip.read(I8155::kPortC, 0, {0x34, 0x56, 0x07}) == 0xC7);
}

TEST_CASE("8155: the timer's square wave, one clock longer high when odd", "[i8155]") {
  I8155 chip;
  chip.reset(0);
  set_timer(chip, 9, 1, 100);
  chip.write(I8155::kCommand, kStart, 100);
  CHECK(chip.next_edge(100) == 105);
  chip.run_to(104);
  CHECK(chip.timer_output(104));
  chip.run_to(105);
  CHECK_FALSE(chip.timer_output(105));
  CHECK(chip.next_edge(105) == 109);
  chip.run_to(109);
  CHECK(chip.timer_output(109));
  CHECK((chip.read(I8155::kCommand, 109, {}) & 0x40) != 0);
  CHECK((chip.read(I8155::kCommand, 109, {}) & 0x40) == 0);
  chip.write(I8155::kCommand, kStop, 110);
  CHECK(chip.next_edge(110) == INT64_MAX);
  CHECK(chip.timer_output(116));
}

TEST_CASE("8155: a start while it runs waits for the end of the count", "[i8155]") {
  I8155 chip;
  chip.reset(0);
  set_timer(chip, 10, 1, 0);
  chip.write(I8155::kCommand, kStart, 0);
  set_timer(chip, 20, 1, 3);
  chip.write(I8155::kCommand, kStart, 3);
  CHECK(chip.timer_period() == 10);
  chip.run_to(12);
  CHECK(chip.timer_period() == 20);
  CHECK(chip.next_edge(12) == 20);
}

TEST_CASE("8155: one pulse, or no more after this count", "[i8155]") {
  I8155 chip;
  chip.reset(0);
  set_timer(chip, 10, 2, 0); // a single pulse
  chip.write(I8155::kCommand, kStart, 0);
  CHECK(chip.next_edge(0) == 9);
  chip.run_to(9);
  CHECK_FALSE(chip.timer_output(9));
  chip.run_to(10);
  CHECK_FALSE(chip.timer_running());

  set_timer(chip, 10, 1, 20);
  chip.write(I8155::kCommand, kStart, 20);
  chip.write(I8155::kCommand, kStopAtEnd, 22);
  chip.run_to(29);
  CHECK(chip.timer_running());
  chip.run_to(30);
  CHECK_FALSE(chip.timer_running());
}
