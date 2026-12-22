// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/mc146818/mc146818.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <vector>

using vitrine::devices::Mc146818;

namespace {

void poke(Mc146818& rtc, std::uint8_t reg, std::uint8_t value) {
  rtc.set_address(reg);
  rtc.write(value);
}

std::uint8_t peek(Mc146818& rtc, std::uint8_t reg) {
  rtc.set_address(reg);
  return rtc.read();
}

void seconds(Mc146818& rtc, int count) {
  for (int i = 0; i < 1'000'000 * count; ++i) {
    rtc.tick();
  }
}

} // namespace

TEST_CASE("MC146818: fixed start and 24-hour BCD time", "[mc146818]") {
  Mc146818 rtc;
  CHECK(peek(rtc, 9) == 0x86); // year
  CHECK(peek(rtc, 8) == 0x01);
  CHECK(peek(rtc, 7) == 0x01);
  CHECK(peek(rtc, 6) == 0x04);
  CHECK(peek(rtc, 4) == 0);
  CHECK(peek(rtc, 2) == 0);
  CHECK(peek(rtc, 0) == 0);
  CHECK((peek(rtc, 13) & 0x80) != 0); // VRT

  rtc.set_time(99, 12, 31, 4, 23, 59, 58);
  CHECK(peek(rtc, 9) == 0x99);
  CHECK(peek(rtc, 8) == 0x12);
  CHECK(peek(rtc, 7) == 0x31);
  CHECK(peek(rtc, 4) == 0x23);
  seconds(rtc, 2);
  CHECK(peek(rtc, 0) == 0);
  CHECK(peek(rtc, 2) == 0);
  CHECK(peek(rtc, 4) == 0);
  CHECK(peek(rtc, 7) == 0x01);
  CHECK(peek(rtc, 8) == 0x01);
  CHECK(peek(rtc, 9) == 0);
}

TEST_CASE("MC146818: binary and BCD 12-hour time", "[mc146818]") {
  Mc146818 rtc;
  poke(rtc, 11, 0x06); // DM=1, 24-hour
  rtc.set_time(24, 6, 15, 6, 15, 30, 12);
  CHECK(peek(rtc, 9) == 24);
  CHECK(peek(rtc, 8) == 6);
  CHECK(peek(rtc, 7) == 15);
  CHECK(peek(rtc, 4) == 15);
  CHECK(peek(rtc, 2) == 30);
  CHECK(peek(rtc, 0) == 12);

  poke(rtc, 11, 0x06); // binary, 24-hour
  rtc.set_time(25, 7, 16, 3, 23, 45, 56);
  CHECK(peek(rtc, 9) == 25);
  CHECK(peek(rtc, 4) == 23);

  poke(rtc, 11, 0x00); // BCD, 12-hour
  rtc.set_time(26, 8, 17, 2, 15, 30, 20);
  CHECK(peek(rtc, 4) == 0x83); // 3 PM
  CHECK(peek(rtc, 2) == 0x30);
  CHECK(peek(rtc, 0) == 0x20);
  rtc.set_time(26, 8, 17, 2, 0, 5, 6);
  CHECK(peek(rtc, 4) == 0x12); // 12 AM: midnight is 12 in 12-hour mode

  poke(rtc, 11, 0x04); // binary, 12-hour
  rtc.set_time(26, 8, 17, 2, 15, 30, 20);
  CHECK(peek(rtc, 4) == (0x80 | 3)); // 3 PM: the PM bit and the hour
}

TEST_CASE("MC146818: SET holds the update and leap-day rollover", "[mc146818]") {
  Mc146818 rtc;
  rtc.set_time(0, 2, 28, 1, 23, 59, 59);
  seconds(rtc, 1);
  CHECK(peek(rtc, 7) == 0x29); // 2000 is treated as divisible by four
  CHECK(peek(rtc, 8) == 0x02);

  poke(rtc, 11, 0x82); // SET, 24-hour, BCD
  rtc.set_time(12, 3, 1, 1, 12, 34, 56);
  seconds(rtc, 3);
  CHECK(peek(rtc, 0) == 0x56);
  CHECK(peek(rtc, 2) == 0x34);
  CHECK(peek(rtc, 4) == 0x12);
  poke(rtc, 11, 0x02);
  seconds(rtc, 1);
  CHECK(peek(rtc, 0) == 0x57);
}

TEST_CASE("MC146818: control/status flags and battery RAM", "[mc146818]") {
  Mc146818 rtc;
  poke(rtc, 12, 0xFF);
  poke(rtc, 13, 0xFF);
  CHECK(peek(rtc, 12) == 0);
  CHECK(peek(rtc, 13) == 0x80);

  const std::array<std::uint8_t, Mc146818::kRamSize> data{
      0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
  };
  rtc.set_ram(data);
  for (int i = 0; i < Mc146818::kRamSize; ++i) {
    CHECK(peek(rtc, static_cast<std::uint8_t>(14 + i)) == rtc.ram()[static_cast<std::size_t>(i)]);
  }
  CHECK(peek(rtc, 14) == 0x11);
  CHECK(peek(rtc, 21) == 0x88);
  CHECK(peek(rtc, 22) == 0);
}

TEST_CASE("MC146818: savestate round-trip", "[mc146818]") {
  Mc146818 a;
  a.set_time(88, 7, 4, 1, 18, 27, 33);
  seconds(a, 2);
  std::array<std::uint8_t, Mc146818::kRamSize> data{};
  data[0] = 0xA5;
  data[49] = 0x5A;
  a.set_ram(data);
  poke(a, 11, 0x02);

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    a.sync_state(writer);
  }
  Mc146818 b;
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    b.sync_state(reader);
  }
  CHECK(peek(b, 9) == 0x88);
  CHECK(peek(b, 8) == 0x07);
  CHECK(peek(b, 7) == 0x04);
  CHECK(peek(b, 4) == 0x18);
  CHECK(peek(b, 14) == 0xA5);
  CHECK(peek(b, 63) == 0x5A);
  seconds(b, 1);
  CHECK(peek(b, 0) == 0x36);
}

TEST_CASE("MC146818: update in progress, and the update-ended and alarm interrupts", "[mc146818]") {
  Mc146818 rtc;
  rtc.set_time(86, 1, 1, 4, 12, 59, 58);
  poke(rtc, 10, 0x20); // the crystal's divider, no periodic rate
  poke(rtc, 11, 0x32); // AIE, UIE, 24-hour
  poke(rtc, 1, 0x00);
  poke(rtc, 3, 0xC0); // any minute
  poke(rtc, 5, 0x13);

  rtc.advance(997'000);
  CHECK((peek(rtc, 10) & 0x80) == 0);
  rtc.advance(1'000); // the update's 1,984 microseconds and 244 before them
  CHECK((peek(rtc, 10) & 0x80) != 0);
  CHECK(peek(rtc, 0) == 0x58);
  CHECK_FALSE(rtc.irq());
  rtc.advance(2'000);
  CHECK((peek(rtc, 10) & 0x80) == 0);
  CHECK(peek(rtc, 0) == 0x59);
  CHECK(rtc.irq());
  CHECK(peek(rtc, 12) == 0x90); // IRQF and UF, and reading them clears them
  CHECK(peek(rtc, 12) == 0);
  CHECK_FALSE(rtc.irq());

  rtc.advance(1'000'000);
  CHECK(peek(rtc, 4) == 0x13);
  CHECK(peek(rtc, 12) == 0xB0); // 13:00:00, the alarm
}

TEST_CASE("MC146818: the periodic interrupt's rates", "[mc146818]") {
  Mc146818 rtc;
  const auto count = [&](std::uint8_t rate) {
    poke(rtc, 10, static_cast<std::uint8_t>(0x20 | rate));
    peek(rtc, 12);
    int interrupts = 0;
    rtc.set_address(12);
    for (int i = 0; i < 100'000; ++i) {
      rtc.advance(10);
      if (rtc.irq()) {
        ++interrupts;
        rtc.read();
      }
    }
    return interrupts;
  };
  poke(rtc, 11, 0x42); // PIE
  CHECK(count(0) == 0);
  CHECK(count(1) == 256);
  CHECK(count(2) == 128);
  CHECK(count(3) == 8192);
  CHECK(count(6) == 1024);
  CHECK(count(15) == 2);
  poke(rtc, 11, 0x02);
  CHECK(count(6) == 0);
  CHECK((peek(rtc, 12) & 0x40) != 0); // the flag is set all the same
}

TEST_CASE("MC146818: the divider's reset stops the clock, and it starts half a second on", "[mc146818]") {
  Mc146818 rtc;
  poke(rtc, 10, 0x60);
  rtc.advance(5'000'000);
  CHECK(peek(rtc, 0) == 0);
  poke(rtc, 10, 0x20);
  rtc.advance(499'000);
  CHECK(peek(rtc, 0) == 0);
  rtc.advance(2'000);
  CHECK(peek(rtc, 0) == 1);
}
