// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mm58167/mm58167.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mm58167;

namespace {

constexpr int kHz = 1'000'000;
constexpr int kStatus = 0x10;
constexpr int kEnable = 0x11;

} // namespace

TEST_CASE("MM58167 counts", "[apple3][rtc]") {
  Mm58167 clock(kHz);
  CHECK_FALSE(clock.start("yesterday"));
  CHECK_FALSE(clock.start("1983-13-01 00:00:00"));
  REQUIRE(clock.start("1983-12-31 23:59:58")); // a Saturday
  CHECK(clock.peek(2) == 0x58);
  CHECK(clock.peek(3) == 0x59);
  CHECK(clock.peek(4) == 0x23);
  CHECK(clock.peek(5) == 7);
  CHECK(clock.peek(6) == 0x31);
  CHECK(clock.peek(7) == 0x12);
  clock.advance(kHz + kHz / 1000 * 234);
  CHECK(clock.peek(2) == 0x59);
  CHECK(clock.peek(1) == 0x23);
  CHECK(clock.peek(0) == 0x40);
  clock.advance(kHz);
  CHECK(clock.peek(2) == 0x00);
  CHECK(clock.peek(4) == 0x00);
  CHECK(clock.peek(5) == 1);
  CHECK(clock.peek(6) == 0x01);
  CHECK(clock.peek(7) == 0x01);

  clock.write(4, 0x17);
  CHECK(clock.read(4) == 0x17);
  clock.write(0x12, 0xFF);
  CHECK(clock.read(4) == 0);
}

TEST_CASE("MM58167 interrupts", "[apple3][rtc]") {
  Mm58167 clock(kHz);
  REQUIRE(clock.start("1983-06-15 12:00:00"));
  clock.advance(kHz);
  CHECK_FALSE(clock.irq()); // none is enabled
  clock.write(kEnable, 0x04);
  clock.advance(kHz - 1000);
  CHECK_FALSE(clock.irq());
  clock.advance(1000);
  CHECK(clock.irq());
  CHECK(clock.peek(kStatus) == 0x04);
  CHECK(clock.read(kStatus) == 0x04);
  CHECK_FALSE(clock.irq());

  // The memory: at five seconds, whatever the rest is.
  for (int reg = 0x08; reg < 0x10; ++reg) {
    clock.write(reg, 0xFF);
  }
  clock.write(0x0A, 0x05);
  clock.write(kEnable, 0x01);
  clock.advance(3 * kHz - 1000);
  CHECK_FALSE(clock.irq());
  clock.advance(1000);
  CHECK(clock.read(kStatus) == 0x01);
  clock.advance(kHz / 2);
  CHECK_FALSE(clock.irq()); // only as it becomes equal
}
