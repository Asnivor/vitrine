// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The MC6821 PIA (devices/io/mc6821): the DDR and data registers through CRx bit 2, port A reading its pins and
// port B its outputs, and CB2's manual mode and write strobe.

#include "devices/io/mc6821/mc6821.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("MC6821: DDR and data registers, and what the ports read", "[mc6821]") {
  Mc6821 pia;
  pia.reset();
  CHECK(pia.a_output() == 0xFF);  // all inputs, pulled high
  pia.write(0, 0x0F);             // CRA bit 2 clear: DDRA
  CHECK(pia.read(0) == 0x0F);
  pia.write(1, 0x04);  // data
  pia.write(0, 0x05);
  CHECK(pia.a_output() == 0xF5);  // low nibble driven, high nibble pulled up
  pia.input_a = 0xBF;             // an input held low (bit 6)
  CHECK(pia.read(0) == 0xB5);
  pia.write(2, 0xFF);  // DDRB: all outputs
  pia.write(3, 0x04);
  pia.write(2, 0x42);
  CHECK(pia.read(2) == 0x42);
  CHECK(pia.b_output() == 0x42);
}

TEST_CASE("MC6821: CA1 and CB1 interrupts, cleared by reading the port; CA2 manual output", "[mc6821]") {
  Mc6821 pia;
  pia.reset();
  pia.write(1, 0x05);  // CRA: data, IRQA1 on a falling edge
  CHECK(!pia.irq_a());
  pia.set_ca1(false);
  CHECK(pia.irq_a());
  CHECK((pia.read(1) & 0x80) != 0);
  (void)pia.read_access(0);  // the port read clears it
  CHECK(!pia.irq_a());
  pia.write(3, 0x07);  // CRB: IRQB1 on a rising edge
  pia.set_cb1(false);
  CHECK(!pia.irq_b());
  pia.set_cb1(true);
  CHECK(pia.irq_b());
  pia.write(1, 0x34);  // CA2 manual, low (the Atari's cassette motor on)
  CHECK(!pia.ca2());
  pia.write(1, 0x3C);
  CHECK(pia.ca2());
}

TEST_CASE("MC6821: CB2 manual output and the write strobe", "[mc6821]") {
  Mc6821 pia;
  pia.reset();
  pia.write(2, 0xFF);
  pia.write(3, 0x3C);  // manual, CB2 high; data
  CHECK(pia.cb2());
  CHECK(!pia.cb2_fell());
  pia.write(3, 0x34);  // CB2 low
  CHECK(!pia.cb2());
  CHECK(pia.cb2_fell());
  CHECK(!pia.cb2_fell());  // (reported once)
  pia.write(3, 0x2C);      // write strobe, a pulse
  CHECK(pia.cb2());
  pia.write(2, 'A');
  CHECK(pia.cb2_fell());   // the byte strobed
  CHECK(pia.cb2());        // and back up after the pulse
}

TEST_CASE("MC6821: CA2 and CB2's edge latches (Acid800's PIA vectors)", "[mc6821]") {
  Mc6821 pia;
  pia.reset();
  pia.write(1, 0x34);  // CA2 driven low
  pia.write(1, 0x3C);  // (raised: doesn't matter)
  pia.write(1, 0x14);  // input, rising edge: the rise is seen
  CHECK(pia.read(1) == 0x54);
  pia.write(1, 0x00);  // reading the DDR doesn't clear it
  CHECK(pia.read(1) == 0x40);
  pia.write(1, 0x04);
  (void)pia.read_access(0);  // reading port A does
  CHECK(pia.read(1) == 0x04);
  pia.write(1, 0x34);
  pia.write(1, 0x2C);  // pulse mode cancels the pending edge
  pia.write(1, 0x14);
  CHECK(pia.read(1) == 0x14);
  // CB2: low then high, then any input mode; bit 3 set lets it interrupt
  pia.write(3, 0x34);
  pia.write(3, 0x3C);
  pia.write(3, 0x0C);
  CHECK(pia.read(3) == 0x4C);
  CHECK(pia.irq_b());
  pia.write(3, 0x24);  // an output mode clears it
  CHECK(pia.read(3) == 0x24);
  CHECK(!pia.irq_b());
}
