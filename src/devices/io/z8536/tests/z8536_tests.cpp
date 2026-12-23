// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8536/z8536.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::Z8536;
using Address = Z8536::Address;
using Port = Z8536::Port;

namespace {

void set_register(Z8536& chip, int address, int value) {
  chip.write(Address::Control, static_cast<std::uint8_t>(address));
  chip.write(Address::Control, static_cast<std::uint8_t>(value));
}

int get_register(Z8536& chip, int address) {
  chip.write(Address::Control, static_cast<std::uint8_t>(address));
  return chip.read(Address::Control);
}

// Out of the reset state it powers on in, by the sequence the KC compact's firmware uses.
Z8536 started() {
  Z8536 chip;
  (void)chip.read(Address::Control);
  chip.write(Address::Control, 0);
  (void)chip.read(Address::Control);
  set_register(chip, 0x00, 0x01);
  chip.write(Address::Control, 0x22);
  return chip;
}

// Counter 3's count input (PC1) taken high and low again, its gate high.
void count_pulse(Z8536& chip) {
  chip.set_pins(Port::C, 0x0A);
  chip.set_pins(Port::C, 0x08);
}

} // namespace

TEST_CASE("Z8536: reset hides the registers until its bit is cleared", "[devices][z8536]") {
  Z8536 chip;
  CHECK(chip.read(Address::Control) == 0x01);
  chip.write(Address::Control, 0x23);  // bit 0 set: still in reset
  CHECK(chip.read(Address::Control) == 0x01);
  chip.write(Address::Control, 0x00);
  set_register(chip, 0x23, 0x5A);
  CHECK(get_register(chip, 0x23) == 0x5A);
  // the pointer stays, and a read leaves the next write to set it
  CHECK(chip.read(Address::Control) == 0x5A);
}

TEST_CASE("Z8536: a port's direction and polarity", "[devices][z8536]") {
  auto chip = started();
  set_register(chip, 0x22, 0x81);  // bits 7 and 0 inverted
  set_register(chip, 0x23, 0x0F);  // the lower half inputs
  chip.write(Address::DataA, 0x90);
  CHECK(chip.pins(Port::A) == 0xFF);  // the port is not enabled yet
  set_register(chip, 0x01, 0x04);
  chip.set_pins(Port::A, 0x05);
  CHECK(chip.pins(Port::A) == 0x15);
  CHECK(chip.read(Address::DataA) == 0x94);
  // port C's upper half keeps the bits it marks
  set_register(chip, 0x01, 0x14);
  chip.write(Address::DataC, 0x0F);
  CHECK((chip.pins(Port::C) & 0x0F) == 0x0F);
  chip.write(Address::DataC, 0xE0);
  CHECK((chip.pins(Port::C) & 0x0F) == 0x0E);
}

TEST_CASE("Z8536: a counter counts its input's edges from its trigger", "[devices][z8536]") {
  auto chip = started();
  set_register(chip, 0x06, 0x0E);  // PC0 the output, the rest inputs
  set_register(chip, 0x1A, 0x00);
  set_register(chip, 0x1B, 0x03);
  set_register(chip, 0x1E, 0xFC);  // continuous, all four external lines, retriggered, a pulse
  set_register(chip, 0x01, 0x10);
  set_register(chip, 0x0C, 0x04);
  chip.set_pins(Port::C, 0x08);
  count_pulse(chip);
  CHECK((get_register(chip, 0x0C) & 1) == 0);  // never triggered
  chip.set_pins(Port::C, 0x0C);
  chip.set_pins(Port::C, 0x08);
  count_pulse(chip);  // the edge that loads it
  CHECK(chip.current_count(2) == 3);
  int pulses = 0;
  for (int edge = 1; edge <= 9; ++edge) {
    count_pulse(chip);
    const bool high = (chip.pins(Port::C) & 1) != 0;
    CHECK(high == (edge % 3 == 0));
    pulses += high ? 1 : 0;
  }
  CHECK(pulses == 3);
  // without its gate it stands still
  chip.set_pins(Port::C, 0x00);
  const auto held = chip.current_count(2);
  chip.set_pins(Port::C, 0x02);
  chip.set_pins(Port::C, 0x00);
  CHECK(chip.current_count(2) == held);
}

TEST_CASE("Z8536: a timer counts half its clock, once", "[devices][z8536]") {
  auto chip = started();
  set_register(chip, 0x16, 0x00);
  set_register(chip, 0x17, 0x0A);
  set_register(chip, 0x1C, 0x00);
  set_register(chip, 0x01, 0x40);
  CHECK_FALSE(chip.clocked_counters());
  set_register(chip, 0x0A, 0xC6);  // its interrupt enabled, gate open, triggered
  CHECK(chip.clocked_counters());
  set_register(chip, 0x00, 0x80);
  int ticks = 0;
  while (!chip.interrupt() && ticks < 100) {
    chip.tick();
    ++ticks;
  }
  CHECK(ticks == 22);  // one edge loads it, ten count
  chip.tick();
  chip.tick();
  CHECK_FALSE(chip.clocked_counters());
  set_register(chip, 0x0A, 0x24);  // clear the pending interrupt
  CHECK_FALSE(chip.interrupt());
}
