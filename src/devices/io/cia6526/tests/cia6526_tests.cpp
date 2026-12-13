// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CIA: the timers' latencies and periods, the interrupt controller, the ports and the time of day.

#include "devices/io/cia6526/cia6526.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine::devices;

TEST_CASE("Cia6526: a continuous timer underflows every latch + 1 cycles and raises INT", "[cia6526]") {
  Cia6526 cia;
  cia.write(0x04, 10);
  cia.write(0x05, 0);
  cia.write(0x0D, 0x81);  // timer A's interrupt enabled
  cia.write(0x0E, 0x11);  // start, force load, continuous
  std::vector<int> irqs;
  for (int cycle = 1; cycle <= 60; ++cycle) {
    cia.tick();
    if (cia.irq()) {
      irqs.push_back(cycle);
      CHECK((cia.read(0x0D) & 0x81) == 0x81);  // read: acknowledged
    }
  }
  REQUIRE(irqs.size() >= 3);
  // the first: the counter is loaded, counts from the third cycle, underflows, and INT follows a cycle on
  CHECK(irqs[0] == 4 + 10);
  CHECK(irqs[1] - irqs[0] == 11);
  CHECK(irqs[2] - irqs[1] == 11);
}

TEST_CASE("Cia6526: a one-shot timer stops; the ICR clears on a read; masked sources only flag", "[cia6526]") {
  Cia6526 cia;
  cia.write(0x06, 3);
  cia.write(0x07, 0);
  cia.write(0x0F, 0x19);  // timer B: start, force load, one-shot
  for (int i = 0; i < 20; ++i) {
    cia.tick();
  }
  CHECK((cia.peek(0x0F) & 0x01) == 0);  // stopped
  CHECK(cia.peek(0x0D) == 0x02);        // flagged, not enabled: bit 7 clear
  CHECK_FALSE(cia.irq());
  CHECK(cia.read(0x0D) == 0x02);
  cia.tick();
  CHECK(cia.peek(0x0D) == 0x00);
  // enabling a source already flagged raises INT
  cia.write(0x0F, 0x19);
  for (int i = 0; i < 20; ++i) {
    cia.tick();
  }
  CHECK_FALSE(cia.irq());
  cia.write(0x0D, 0x82);
  cia.tick();
  cia.tick();
  CHECK(cia.irq());
  CHECK((cia.read(0x0D) & 0x82) == 0x82);
  cia.tick();
  CHECK_FALSE(cia.irq());
}

TEST_CASE("Cia6526: ports drive their outputs and read what is pulled low outside", "[cia6526]") {
  Cia6526 cia;
  CHECK(cia.read(0x00) == 0xFF);  // all inputs, pulled up
  cia.write(0x02, 0xFF);
  cia.write(0x00, 0xFE);          // the keyboard scan: row 0 driven low
  CHECK(cia.port_a_driven() == 0xFE);
  cia.set_port_b_input(0xDF);     // a key on row 0 pulls column 5 low
  CHECK(cia.read(0x01) == 0xDF);
  // PB6 shows timer A's underflows when asked (toggle mode)
  cia.write(0x04, 2);
  cia.write(0x05, 0);
  cia.write(0x0E, 0x17);  // start, PB6 on, toggle, force load
  cia.set_port_b_input(0xFF);
  const std::uint8_t first = cia.read(0x01) & 0x40;
  for (int i = 0; i < 6; ++i) {
    cia.tick();
  }
  CHECK((cia.read(0x01) & 0x40) != first);
}

TEST_CASE("Cia6526: the time of day counts from the mains, latches on reading the hours, and alarms",
          "[cia6526]") {
  Cia6526 cia;
  cia.write(0x0E, 0x80);  // 50 Hz
  // set 1:59:59.8 AM, which starts it on writing the tenths
  cia.write(0x0B, 0x01);
  cia.write(0x0A, 0x59);
  cia.write(0x09, 0x59);
  cia.write(0x08, 0x08);
  // the alarm at 2:00:00.0
  cia.write(0x0F, 0x80);
  cia.write(0x0B, 0x02);
  cia.write(0x0A, 0x00);
  cia.write(0x09, 0x00);
  cia.write(0x08, 0x00);
  cia.write(0x0F, 0x00);
  cia.write(0x0D, 0x84);
  for (int i = 0; i < 5; ++i) {
    cia.tod_pulse();
  }
  CHECK(cia.peek(0x08) == 0x09);
  // reading the hours latches the time until the tenths are read
  CHECK(cia.read(0x0B) == 0x01);
  for (int i = 0; i < 5; ++i) {
    cia.tod_pulse();
  }
  CHECK(cia.read(0x0A) == 0x59);
  CHECK(cia.read(0x08) == 0x09);
  CHECK(cia.read(0x0B) == 0x02);  // the latch released: now 2:00:00.0
  CHECK(cia.read(0x08) == 0x00);
  cia.tick();
  cia.tick();
  cia.tick();
  CHECK(cia.irq());
  CHECK((cia.read(0x0D) & 0x84) == 0x84);
  // 12 written to the hours flips AM/PM, and writing the hours stops the clock
  cia.write(0x0B, 0x12);
  CHECK(cia.peek(0x0B) == 0x92);
  for (int i = 0; i < 50; ++i) {
    cia.tod_pulse();
  }
  CHECK(cia.peek(0x08) == 0x00);
}

TEST_CASE("Cia6526: the serial pins transfer a byte on CNT rising edges", "[cia6526]") {
  Cia6526 sender, receiver;
  receiver.write(13, 0x88);
  sender.write(4, 3);
  sender.write(5, 0);
  sender.write(14, 0x51);
  sender.write(12, 0xa6);
  for (int i = 0; i < 100; ++i) {
    sender.tick();
    receiver.serial_input(sender.serial_cnt(), sender.serial_sp());
    receiver.tick();
  }
  CHECK(receiver.read(12) == 0xa6);
  CHECK((receiver.read(13) & 0x88) == 0x88);
}
