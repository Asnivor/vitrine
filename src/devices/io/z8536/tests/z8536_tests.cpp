// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8536/z8536.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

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

TEST_CASE("Z8536: a port's pattern asks for an interrupt and the acknowledge gives its vector", "[devices][z8536]") {
  auto chip = started();
  (void)chip.read(Address::Control);
  set_register(chip, 0x2B, 0xFF);  // port B: inputs
  set_register(chip, 0x28, 0x06);  // any matching bit asks, its number in the vector
  set_register(chip, 0x2F, 0x90);  // bits 7 and 4
  set_register(chip, 0x2E, 0x10);  // bit 4 by its edge, bit 7 by its level
  set_register(chip, 0x2D, 0x80);  // bit 7 high, bit 4 falling
  set_register(chip, 0x03, 0x60);
  set_register(chip, 0x09, 0xC0);  // the port's interrupt enabled
  set_register(chip, 0x01, 0x80);
  chip.set_pins(Port::B, 0x10);
  set_register(chip, 0x00, 0x88);  // interrupts on, port B's vector with what happened
  CHECK_FALSE(chip.interrupt());
  CHECK_FALSE(chip.acknowledge().has_value());

  chip.set_pins(Port::B, 0x90);
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0x6E);  // bit 7
  CHECK_FALSE(chip.interrupt());      // under service
  CHECK(get_register(chip, 0x09) == 0xE2);
  set_register(chip, 0x09, 0x20);     // done
  CHECK(get_register(chip, 0x09) == 0x40);

  chip.set_pins(Port::B, 0x80);       // bit 4 falls
  CHECK(chip.acknowledge() == 0x68);
  set_register(chip, 0x09, 0x20);
  chip.set_pins(Port::B, 0x90);       // and rises: not asked for
  CHECK_FALSE(chip.interrupt());
}

// ABCenix's floppy driver on the Luxor ABC 1600 takes the controller's line out of the pattern while it serves it, and
// puts it back when it waits for the next: by then the line may be up already.
TEST_CASE("Z8536: a level that is there when its bit is let into the pattern asks at once", "[devices][z8536]") {
  auto chip = started();
  (void)chip.read(Address::Control);
  set_register(chip, 0x2B, 0xFF);  // port B: inputs
  set_register(chip, 0x28, 0x06);  // any matching bit asks, its number in the vector
  set_register(chip, 0x2D, 0xFF);  // high levels
  set_register(chip, 0x2F, 0x00);  // of none
  set_register(chip, 0x03, 0x60);
  set_register(chip, 0x09, 0xC0);
  set_register(chip, 0x01, 0x80);
  set_register(chip, 0x00, 0x88);
  chip.set_pins(Port::B, 0x00);
  chip.set_pins(Port::B, 0x80);    // the line rises unseen
  CHECK_FALSE(chip.interrupt());
  set_register(chip, 0x2F, 0x80);  // and is let in
  CHECK(chip.interrupt());
  CHECK(chip.acknowledge() == 0x6E);
  set_register(chip, 0x2F, 0x00);
  set_register(chip, 0x09, 0x20);  // done
  CHECK_FALSE(chip.interrupt());
  set_register(chip, 0x2F, 0x01);  // another bit, which is low
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("Z8536: a counter's interrupt gives the counters' vector with its number", "[devices][z8536]") {
  auto chip = started();
  (void)chip.read(Address::Control);
  set_register(chip, 0x04, 0x40);
  set_register(chip, 0x1E, 0x80);  // counter 3: continuous, from the clock
  set_register(chip, 0x1A, 0x00);
  set_register(chip, 0x1B, 0x02);
  set_register(chip, 0x01, 0x10);
  set_register(chip, 0x0C, 0xC6);  // its interrupt enabled, gate and trigger
  set_register(chip, 0x00, 0x84);
  for (int tick = 0; tick < 16 && !chip.interrupt(); ++tick) {
    chip.tick();
  }
  REQUIRE(chip.interrupt());
  CHECK(chip.acknowledge() == 0x40);
  CHECK((get_register(chip, 0x0C) & 0x80) != 0);
}

TEST_CASE("Z8536: save restores a half-counted counter and both continue alike", "[devices][z8536]") {
  auto chip = started();
  set_register(chip, 0x16, 0x00);
  set_register(chip, 0x17, 0x0A);
  set_register(chip, 0x1C, 0x80);
  set_register(chip, 0x01, 0x40);
  set_register(chip, 0x0A, 0xC6);

  chip.tick();
  chip.tick(); // load 10
  chip.tick();
  chip.tick(); // count 9
  CHECK(chip.current_count(0) == 9);

  std::vector<std::byte> blob;
  auto writer = vitrine::emu::StateArchive::writer(blob);
  chip.sync_state(writer);

  Z8536 restored;
  auto reader = vitrine::emu::StateArchive::reader(blob);
  restored.sync_state(reader);
  for (int tick = 0; tick < 20; ++tick) {
    chip.tick();
    restored.tick();
  }
  CHECK(restored.current_count(0) == chip.current_count(0));
  CHECK(restored.interrupt() == chip.interrupt());
  CHECK(restored.acknowledge().has_value() == chip.acknowledge().has_value());
}
