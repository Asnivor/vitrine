// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/rtc/s3511/s3511.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using namespace vitrine;
using devices::S3511;

namespace {

constexpr unsigned kReadAll = S3511::kDateTime << 1 | 1;

std::array<std::uint8_t, 7> all(S3511& chip) {
  std::array<std::uint8_t, 7> bytes{};
  chip.begin(kReadAll);
  for (std::uint8_t& byte : bytes) {
    byte = chip.read_byte();
  }
  return bytes;
}
void seconds(S3511& chip, int count) {
  for (int clock = 0; clock < count * S3511::kClockHz; ++clock) {
    chip.clock();
  }
}

} // namespace

TEST_CASE("S-3511A: the end of February", "[s3511]") {
  S3511 chip;
  chip.power_on();
  chip.set_time(2000, 2, 28, 1, 23, 59, 59);
  seconds(chip, 1);
  CHECK(all(chip) == std::array<std::uint8_t, 7>{0x00, 0x02, 0x29, 0x02, 0x00, 0x00, 0x00});
  chip.set_time(2001, 12, 31, 6, 23, 59, 58);
  seconds(chip, 2);
  CHECK(all(chip) == std::array<std::uint8_t, 7>{0x02, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00});
}

TEST_CASE("S-3511A: twelve hours and twelve", "[s3511]") {
  S3511 chip;
  chip.power_on();
  chip.begin(kReadAll & ~1U); // still as it comes: without 24 hours
  for (const int byte : {0x01, 0x01, 0x01, 0x01, 0x11, 0x59, 0x59}) {
    chip.write_byte(static_cast<std::uint8_t>(byte));
  }
  seconds(chip, 1);
  CHECK(all(chip)[4] == 0x80);
  CHECK(all(chip)[2] == 0x01);
}

TEST_CASE("S-3511A: its state, and an alarm", "[s3511]") {
  S3511 chip;
  chip.power_on();
  constexpr unsigned kState = S3511::kStatus << 1;
  chip.begin(kState | 1);
  CHECK((chip.read_byte() & 0x80) != 0); // the battery was empty
  CHECK(chip.read_byte() == 0xFF);       // and there is no more of it
  chip.begin(kState | 1);
  CHECK((chip.read_byte() & 0x80) == 0);
  chip.set_time(2001, 1, 1, 1, 7, 29, 59);
  chip.begin(S3511::kAlarm << 1);
  chip.write_byte(0x07);
  chip.write_byte(0x30);
  chip.begin(kState);
  chip.write_byte(0x60);
  chip.clock();
  CHECK_FALSE(chip.interrupt());
  seconds(chip, 1);
  CHECK(chip.interrupt());
}
