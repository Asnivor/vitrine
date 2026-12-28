// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/lc8951/lc8951.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using vitrine::devices::Lc8951;

namespace {

constexpr int kStatus = 1;
constexpr int kControl0 = 10;
constexpr int kControl1 = 11;

std::array<std::uint8_t, Lc8951::kSectorBytes> sector(std::uint8_t frame) {
  std::array<std::uint8_t, Lc8951::kSectorBytes> bytes{};
  bytes.fill(frame);
  bytes[12] = 0x00;
  bytes[13] = 0x02;
  bytes[14] = frame;
  bytes[15] = 0x01;
  return bytes;
}

void start(Lc8951& chip) {
  chip.reset();
  chip.write(1, 0x62);         // both interrupts, data out
  chip.write(kControl0, 0x84); // decode and write
  chip.write(kControl1, 0x80);
  chip.write(12, 0x00);
  chip.write(13, 0x10);
}

} // namespace

TEST_CASE("LC8951 puts a sector in its buffer and says where", "[lc8951]") {
  Lc8951 chip;
  start(chip);
  chip.receive(sector(0x16));
  CHECK_FALSE(chip.interrupt());
  chip.block();
  CHECK(chip.interrupt());
  CHECK((chip.read(kStatus) & 0x20) == 0);
  CHECK(chip.read(4) == 0x00);
  CHECK(chip.read(5) == 0x02);
  CHECK(chip.read(6) == 0x16);
  CHECK(chip.read(7) == 0x01);
  CHECK(chip.read(8) == 0x00);
  CHECK(chip.read(9) == 0x10);
  CHECK(chip.buffer()[0x1002] == 0x16);
  CHECK(chip.read(15) == 0x00);
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read(15) == 0x00); // until its time is over
  CHECK(chip.step_block() == 2048 - 940);
  CHECK(chip.read(15) == 0x00);
  CHECK(chip.step_block() == 0);
  CHECK(chip.read(15) == 0x80);

  // The next goes behind it; a block without a sector has no header.
  chip.receive(sector(0x17));
  chip.block();
  CHECK(chip.read(8) == 0x30);
  CHECK(chip.read(9) == 0x19);
  chip.block();
  CHECK(chip.read(4) == 0x01);
  CHECK(chip.read(5) == 0x80);
  CHECK(chip.interrupt());
  CHECK(chip.step_block() != 0);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("LC8951 hands bytes over from the trigger on", "[lc8951]") {
  Lc8951 chip;
  start(chip);
  chip.receive(sector(0x20));
  chip.block();
  chip.write(2, 0x03);
  chip.write(3, 0x00);
  chip.write(4, 0x00);
  chip.write(5, 0x10);
  CHECK_FALSE(chip.take_trigger());
  chip.write(6, 0);
  CHECK(chip.take_trigger());
  CHECK(chip.transferring());
  CHECK(chip.take_byte() == 0x00);
  CHECK(chip.take_byte() == 0x02);
  CHECK(chip.take_byte() == 0x20);
  chip.end_transfer();
  CHECK((chip.read(3) & 0xF0) == 0xF0);
  CHECK((chip.read(kStatus) & 0x40) == 0);
  chip.write(7, 0);
  CHECK((chip.read(3) & 0xF0) == 0);
}
