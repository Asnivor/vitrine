// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MSM6242 as software reads and sets it: the digits, a minute's and a year's carry with a leap day, HOLD keeping
// a second back, the 12-hour mode's PM bit, REST and STOP, and a state carried over.

#include "devices/rtc/msm6242/msm6242.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

using vitrine::devices::Msm6242;

namespace {

constexpr std::uint32_t kHz = 1000;  // (a second is a thousand cycles here)

std::string digits(const Msm6242& c) {
  std::string s;
  for (int reg = 0xB; reg >= 0; --reg) {
    s += static_cast<char>('0' + c.read(reg));
  }
  return s;  // YYMMDDHHMMSS (the tens before the units)
}

std::string time_of(const Msm6242& c) {
  const auto d = [&](int tens, int units) {
    const int t = tens == 0x5 ? c.read(tens) & 3 : c.read(tens);  // (H10's bit 2 is PM)
    return std::string{static_cast<char>('0' + t), static_cast<char>('0' + c.read(units))};
  };
  return d(0xB, 0xA) + "-" + d(0x9, 0x8) + "-" + d(0x7, 0x6) + " " + d(0x5, 0x4) + ":" + d(0x3, 0x2) + ":" +
         d(0x1, 0x0);
}

} // namespace

TEST_CASE("MSM6242: the digits count on, across a minute and into a leap day", "[msm6242]") {
  Msm6242 c(kHz);
  c.set_time(92, 2, 28, 23, 59, 58, 5);
  CHECK(time_of(c) == "92-02-28 23:59:58");
  c.advance(kHz);
  CHECK(time_of(c) == "92-02-28 23:59:59");
  c.advance(kHz);
  CHECK(time_of(c) == "92-02-29 00:00:00");  // 1992 was a leap year
  CHECK(c.read(0xC) == 6);  // the weekday on
  c.set_time(93, 2, 28, 23, 59, 59, 0);
  c.advance(kHz);
  CHECK(time_of(c) == "93-03-01 00:00:00");
  c.set_time(99, 12, 31, 23, 59, 59, 0);
  c.advance(kHz);
  CHECK(time_of(c) == "00-01-01 00:00:00");
}

TEST_CASE("MSM6242: HOLD keeps a second back until released", "[msm6242]") {
  Msm6242 c(kHz);
  c.set_time(90, 1, 1, 0, 0, 10, 1);
  c.write(0xD, 0x01);  // HOLD
  c.advance(kHz * 3 / 2);
  CHECK(c.read(0x0) == 0);  // still :10
  c.write(0xD, 0x00);
  CHECK(c.read(0x0) == 1);  // the held second counts
}

TEST_CASE("MSM6242: writing the digits sets the time; 12-hour mode reads PM in H10's bit 2", "[msm6242]") {
  Msm6242 c(kHz);
  c.write(0xF, 0x05);  // REST, 24-hour
  c.write(0x5, 0x01);
  c.write(0x4, 0x05);  // 15:00
  CHECK(c.read(0x5) == 1);
  CHECK(c.read(0x4) == 5);
  c.advance(kHz * 5);
  CHECK(c.read(0x0) == 0);  // REST holds it
  c.write(0xF, 0x01);       // 12-hour (it changes only with REST set)
  c.write(0xF, 0x00);       // run
  CHECK(c.read(0x5) == 0x04);  // 3 PM: tens 0, PM
  CHECK(c.read(0x4) == 3);
  c.write(0xF, 0x02);  // STOP
  c.advance(kHz * 5);
  CHECK(c.read(0x0) == 0);
  c.write(0xF, 0x00);
  c.advance(kHz);
  CHECK(c.read(0x0) == 1);
}

TEST_CASE("MSM6242: a state carries the time and the part-second on", "[msm6242]") {
  Msm6242 c(kHz);
  c.set_time(90, 6, 15, 12, 30, 0, 3);
  c.advance(kHz / 2);
  std::vector<std::byte> bytes;
  {
    auto w = vitrine::emu::StateArchive::writer(bytes);
    c.sync_state(w, "Clock");
  }
  Msm6242 d(kHz);
  {
    auto r = vitrine::emu::StateArchive::reader(bytes);
    d.sync_state(r, "Clock");
  }
  d.advance(kHz / 2);
  CHECK(digits(d) == "900615123001");
}
