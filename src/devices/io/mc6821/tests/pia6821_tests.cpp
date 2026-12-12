// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The full MC6821 (devices/io/mc6821/pia6821): the registers, the ports' electrics, the Cx1 interrupts with their
// delay, the flags' clearing, Cx2 as an output and the strobes.

#include "devices/io/mc6821/pia6821.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Pia6821;

TEST_CASE("Pia6821: DDR and data registers, and what the ports read", "[pia6821]") {
  Pia6821 pia;
  pia.write(0, 0x0F, 0);  // DDRA: low nibble out
  pia.write(1, 0x04, 0);  // CRA: data register
  pia.write(0, 0x05, 0);  // ORA
  CHECK(pia.read(1, 0) == 0x04);
  pia.a.in_sink = 0xFF;
  CHECK(pia.read(0, 0) == 0xF5);  // inputs pulled high, outputs as driven
  pia.a.in_sink = 0x7F;           // the outside sinks PA7
  CHECK(pia.read(0, 0) == 0x75);
  pia.write(1, 0x00, 0);
  CHECK(pia.read(0, 0) == 0x0F);  // DDR again
  // side B: outputs read as driven, inputs from what the outside sources
  pia.write(2, 0xF0, 0);
  pia.write(3, 0x04, 0);
  pia.write(2, 0xA0, 0);
  pia.b.in_source = 0x03;
  CHECK(pia.read(2, 0) == 0xA3);
  CHECK(pia.value_b() == (0xA0 | 0x03 | 0x00));
}

TEST_CASE("Pia6821: Cx1's active edge raises IRQ after its delay; reading the data clears it", "[pia6821]") {
  Pia6821 pia;
  pia.write(1, 0x05, 0);  // CA1 falling edge, IRQ enabled, data register
  pia.set_cx1(pia.a, true, 100);
  CHECK_FALSE(pia.irqa());  // a rising edge: not the active one
  pia.set_cx1(pia.a, false, 200);
  CHECK((pia.read(1, 200) & 0x80) != 0);  // flagged at once
  CHECK_FALSE(pia.irqa());                // the IRQ line after tRS3
  CHECK(pia.next_event() == 200 + pia.irq_delay);
  pia.run_events(200 + pia.irq_delay);
  CHECK(pia.irqa());
  (void)pia.read(0, 300);
  CHECK_FALSE(pia.irqa());
  CHECK((pia.read(1, 300) & 0x80) == 0);
  // CB1 rising edge with the IRQ disabled: flagged, no IRQ
  pia.write(3, 0x06, 400);
  pia.set_cx1(pia.b, true, 400);
  CHECK((pia.read(3, 400) & 0x80) != 0);
  CHECK(pia.next_event() == Pia6821::kNever);
  CHECK_FALSE(pia.irqb());
  // enabling it with the flag set raises IRQ at once
  pia.write(3, 0x07, 410);
  CHECK(pia.irqb());
}

TEST_CASE("Pia6821: CA2 and CB2 as outputs, and the write strobe", "[pia6821]") {
  Pia6821 pia;
  pia.write(1, 0x34, 0);  // CA2 output, low
  CHECK_FALSE(pia.ca2());
  pia.write(1, 0x3C, 0);  // high
  CHECK(pia.ca2());
  pia.write(3, 0x34, 0);
  CHECK_FALSE(pia.cb2());
  pia.write(3, 0x3C, 0);
  CHECK(pia.cb2());
  // CB2 write strobe with E restore: falls after a delay, rises after another
  pia.write(3, 0x2C, 1000);
  CHECK(pia.cb2());
  pia.write(2, 0x55, 1000);
  pia.run_events(1000 + pia.write_strobe_delay);
  CHECK_FALSE(pia.cb2());
  pia.run_events(1000 + pia.write_restore_delay);
  CHECK(pia.cb2());
}
