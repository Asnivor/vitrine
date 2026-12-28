// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/lh5810/lh5810.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Lh5810;

TEST_CASE("LH5810: port directions mix latched outputs with external inputs", "[lh5810][io]") {
  Lh5810 chip;
  chip.write(Lh5810::kDda, 0xF0); // DDA=1 makes PA7-4 outputs
  chip.write(Lh5810::kOpa, 0xA5);
  CHECK(chip.port_a() == 0xAF); // PA7-4 A, PA3-0 released high
  CHECK(chip.read(Lh5810::kOpa, 0x3C, 0) == 0xAC);

  chip.write(Lh5810::kDdb, 0x0F); // DDB=1 makes PB3-0 outputs
  chip.write(Lh5810::kOpb, 0x5A);
  CHECK(chip.port_b() == 0xFA);                    // PB7-4 released high, PB3-0 latch A
  CHECK(chip.read(Lh5810::kOpb, 0, 0xC3) == 0xCA); // output low nibble A, input high nibble C
}

TEST_CASE("LH5810: interrupt mask, PB7 and interrupt flags", "[lh5810][io]") {
  Lh5810 chip;
  chip.write(Lh5810::kMsk, 0x02); // bit 1 enables PB7 input
  CHECK_FALSE(chip.interrupt(0x00));
  CHECK(chip.interrupt(0x80));
  CHECK((chip.read(Lh5810::kMsk, 0, 0x80) & 0x30) == 0x30);

  chip.write(Lh5810::kIf, 0x01);  // set IF0
  chip.write(Lh5810::kMsk, 0x01); // IF0 through the mask
  CHECK(chip.interrupt(0));
  chip.write(Lh5810::kIf, 0x00);
  CHECK_FALSE(chip.interrupt(0));
  chip.write(Lh5810::kU, 0xA7);
  CHECK(chip.read(Lh5810::kU, 0, 0) == 0xA7);
  CHECK((chip.read(Lh5810::kIf, 0, 0) & 0x04) == 0); // U write clears received
}

TEST_CASE("LH5810: serial frame timing and sent flag", "[lh5810][serial]") {
  Lh5810 chip;
  chip.write(Lh5810::kG, 0); // bit rate: 1/32 of the clock
  chip.write(Lh5810::kL, 0xA5);
  CHECK(chip.sending());
  CHECK_FALSE((chip.read(Lh5810::kIf, 0, 0) & Lh5810::kSent) != 0);

  chip.advance(32); // this divider turn starts the frame
  CHECK(chip.sending());
  chip.advance(32 * 11); // ten data/stop ticks follow the start, plus one stop tick
  CHECK_FALSE(chip.sending());
  CHECK((chip.read(Lh5810::kIf, 0, 0) & Lh5810::kSent) != 0);

  chip.write(Lh5810::kF, Lh5810::kToneOut); // enable modulation
  chip.write(Lh5810::kL, 0x00);
  chip.advance(32);
  CHECK(chip.serial_out()); // waiting starts with a one/start state
}

TEST_CASE("LH5810: reset clock and register limits", "[lh5810][io]") {
  Lh5810 chip;
  chip.write(Lh5810::kG, 0);
  chip.advance(128);
  chip.write(Lh5810::kReset, 0);
  CHECK_FALSE(chip.bit_clock());
  chip.write(Lh5810::kDda, 0xFF);
  chip.write(Lh5810::kOpa, 0x123); // writes mask to eight bits
  CHECK(chip.reg(Lh5810::kOpa) == 0x23);
  chip.write(Lh5810::kMsk, 0xFF);
  CHECK(chip.reg(Lh5810::kMsk) == 0x0F);
  chip.reset();
  CHECK(chip.reg(Lh5810::kIf) == Lh5810::kSent);
  CHECK_FALSE(chip.sending());
}

TEST_CASE("LH5810: serial state reload continues the same frame", "[lh5810][serial][state]") {
  Lh5810 a;
  a.write(Lh5810::kG, 0);
  a.write(Lh5810::kL, 0x3C);
  a.advance(64);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);
  a.advance(32 * 20);

  Lh5810 b;
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  b.advance(32 * 10);
  CHECK_FALSE(b.sending());
  CHECK((b.read(Lh5810::kIf, 0, 0) & Lh5810::kSent) != 0);
}
