// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/nsc810/nsc810.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Nsc810;

TEST_CASE("NSC810: a port's lines, one by one", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  CHECK(chip.port(1) == 0xFF); // all inputs
  chip.write(0x05, 0x7F);
  chip.write(0x01, 0x25);
  CHECK(chip.port(1) == 0xA5);
  CHECK(chip.read(0x01, 0x80) == 0xA5);
  CHECK(chip.read(0x01, 0x00) == 0x25);
  chip.write(0x09, 0x01); // clear
  chip.write(0x0D, 0x02); // set
  CHECK(chip.read(0x01, 0x00) == 0x26);
}

TEST_CASE("NSC810: a timer counts, tells and starts again", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  chip.write(0x19, 0x09); // timer 1: counting, by two
  chip.write(0x12, 100);
  chip.write(0x13, 0);
  CHECK(chip.advance(1000) == 0); // not started
  chip.write(0x17, 0);
  CHECK(chip.advance(199) == 0);
  CHECK_FALSE(chip.output(1));
  CHECK(chip.advance(1) == 2);
  CHECK(chip.output(1));
  CHECK(chip.advance(200) == 0); // still up
  CHECK(chip.read(0x12, 0xFF) == 100);
  CHECK_FALSE(chip.output(1));
  CHECK(chip.advance(200) == 2);
  CHECK(chip.advance(150) == 0);
  chip.write(0x16, 0); // stopped
  CHECK_FALSE(chip.output(1));
  CHECK(chip.advance(1000) == 0);
  chip.write(0x17, 0); // it goes on where it was
  CHECK(chip.advance(49) == 0);
  CHECK(chip.advance(1) == 2);
  chip.write(0x16, 0);
  chip.write(0x12, 10); // unless it has something new to count
  chip.write(0x17, 0);
  CHECK(chip.advance(19) == 0);
  CHECK(chip.advance(1) == 2);
}

TEST_CASE("NSC810: the one-shot waits for its gate", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  chip.write(0x18, 0x6C); // by two
  chip.write(0x10, 0x20);
  chip.write(0x11, 0);
  chip.write(0x15, 0);
  CHECK(chip.advance(1000) == 0);
  chip.set_gate(false);
  CHECK(chip.advance(63) == 0);
  CHECK(chip.advance(1) == 1);
  CHECK(chip.advance(1000) == 0);
}

TEST_CASE("NSC810: reset leaves ports and timers stopped", "[nsc810]") {
  Nsc810 chip;
  chip.write(0x05, 0xAA);
  chip.write(0x01, 0x55);
  chip.write(0x19, 0x05);
  chip.write(0x12, 10);
  chip.write(0x13, 0);

  chip.reset();
  CHECK(chip.port(0) == 0xFF);
  CHECK(chip.port(1) == 0xFF);
  CHECK(chip.port(2) == 0xFF);
  CHECK(chip.read(0x10, 0) == 0);
  CHECK(chip.read(0x11, 0) == 0);
  CHECK(chip.read(0x12, 0) == 0);
  CHECK(chip.read(0x13, 0) == 0);
  CHECK(chip.read(0x18, 0) == 0);
  CHECK(chip.read(0x19, 0) == 0);
  CHECK(chip.advance(1000) == 0);
}

TEST_CASE("NSC810: a square-wave timer rises and falls at four clocks", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  chip.write(0x19, 0x05); // square wave
  chip.write(0x12, 4);
  chip.write(0x13, 0);
  chip.write(0x17, 0);
  CHECK(chip.period(1) == 4);

  CHECK(chip.advance(3) == 0);
  CHECK_FALSE(chip.output(1));
  CHECK(chip.advance(1) == 2);
  CHECK(chip.output(1));
  CHECK(chip.advance(4) == 0);
  CHECK_FALSE(chip.output(1));
}

TEST_CASE("NSC810: reading an active count acknowledges its output", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  chip.write(0x19, 0x01); // event counter
  chip.write(0x12, 100);
  chip.write(0x13, 0);
  chip.write(0x17, 0);

  CHECK(chip.advance(100) == 2);
  CHECK(chip.output(1));
  CHECK(chip.read(0x12, 0) == 100);
  CHECK_FALSE(chip.output(1));
  CHECK(chip.read(0x13, 0) == 0);
  CHECK(chip.advance(100) == 2);
  CHECK(chip.output(1));
}

TEST_CASE("NSC810: timer 1 ignores timer 0's 64-clock prescale bit", "[nsc810]") {
  Nsc810 chip;
  chip.reset();
  chip.write(0x19, 0x19); // timer 1 keeps mode 1 and the /2 bit, but not timer 0's /64 bit
  chip.write(0x12, 10);
  chip.write(0x13, 0);
  chip.write(0x17, 0);

  CHECK(chip.read(0x19, 0) == 0x09);
  CHECK(chip.period(1) == 20);
  CHECK(chip.advance(19) == 0);
  CHECK(chip.advance(1) == 2);
}

TEST_CASE("NSC810: state restores a timer midway through a square wave", "[nsc810]") {
  Nsc810 first;
  first.reset();
  first.write(0x19, 0x05);
  first.write(0x12, 100);
  first.write(0x13, 0);
  first.write(0x17, 0);
  CHECK(first.advance(37) == 0);

  std::vector<std::byte> state;
  {
    auto archive = vitrine::emu::StateArchive::writer(state);
    first.sync_state(archive, "Nsc810");
  }

  Nsc810 second;
  second.reset();
  {
    auto archive = vitrine::emu::StateArchive::reader(state);
    second.sync_state(archive, "Nsc810");
  }

  CHECK(first.advance(63) == 2);
  CHECK(second.advance(63) == 2);
  CHECK(first.output(1) == second.output(1));
  CHECK(first.output(1));
  CHECK(first.advance(100) == 0);
  CHECK(second.advance(100) == 0);
  CHECK(first.output(1) == false);
  CHECK(second.output(1) == false);
}
