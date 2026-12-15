// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mos6525/tpi6525.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::devices;

TEST_CASE("Tpi6525: ports, DDR and driven outputs", "[tpi6525]") {
  Tpi6525 tpi;
  // All inputs pulled high.
  CHECK(tpi.read(0) == 0xFF);
  CHECK(tpi.read(1) == 0xFF);
  CHECK(tpi.ddr_a() == 0);
  // Port A: low nibble outputs, high nibble inputs pulled high; one input pulled low outside.
  std::uint8_t driven_a = 0;
  tpi.out_pa = [&](std::uint8_t v) { driven_a = v; };
  tpi.in_pa = [] { return std::uint8_t(0xDF); };
  tpi.write(3, 0x0F);
  CHECK(driven_a == 0xF0);
  tpi.write(0, 0x05);
  CHECK(driven_a == 0xF5);
  CHECK(tpi.read(0) == 0xD5);
  // Port B: input lines changed from outside.
  tpi.set_pb_line(2, false);
  CHECK(tpi.read(1) == 0xFB);
  // Register file.
  tpi.write(6, 0x3C);
  CHECK(tpi.read(6) == 0x3C);
  CHECK(tpi.read(7) == 0);
}

TEST_CASE("Tpi6525: interrupt mode latches falling edges and AIR clears them", "[tpi6525]") {
  Tpi6525 tpi;
  bool irq = false;
  int irq_calls = 0;
  tpi.out_irq = [&](bool on) {
    irq = on;
    ++irq_calls;
  };
  tpi.write(5, 0xFF);      // all PC interrupt inputs enabled
  tpi.write(6, 0x01);      // interrupt mode, not prioritized
  CHECK_FALSE(irq);
  tpi.set_pc_line(0, false);  // falling edge on I0
  CHECK(irq);
  CHECK(tpi.read(2) == 0x21);  // IRQ bit 5 and event bit 0 latched
  CHECK((tpi.irq_latch() & 1) != 0);
  tpi.set_pc_line(1, false);   // falling edge on I1
  CHECK((tpi.irq_latch() & 2) != 0);
  // AIR reports both pending sources; reading it clears every event and the IRQ output.
  CHECK(tpi.read(7) == 0x03);
  CHECK_FALSE(irq);
  CHECK(tpi.air() == 0);
  CHECK(tpi.irq_latch() == 0);
  // A rising edge does not trigger inputs 0-2; input 3 by CR bit 2 (1 = rising).
  tpi.set_pc_line(0, true);
  CHECK_FALSE(irq);
  tpi.write(6, 0x07);  // interrupt mode, prioritized, I3 rising
  tpi.set_pc_line(3, false);
  CHECK_FALSE(irq);
  tpi.set_pc_line(3, true);
  CHECK(irq);
  // Prioritized AIR returns the highest pending bit (3).
  tpi.set_pc_line(2, false);
  CHECK(tpi.read(7) == 0x08);
  CHECK(irq);
  CHECK(tpi.read(7) == 0x04);
  CHECK_FALSE(irq);
}

TEST_CASE("Tpi6525: interrupt mode port C write clears events and CR drives CA/CB", "[tpi6525]") {
  Tpi6525 tpi;
  int ca_calls = 0, cb_calls = 0;
  bool ca = true, cb = true;
  tpi.out_ca = [&](bool v) {
    ca = v;
    ++ca_calls;
  };
  tpi.out_cb = [&](bool v) {
    cb = v;
    ++cb_calls;
  };
  tpi.write(5, 0x01);  // enable I0
  tpi.write(6, 0x01);  // interrupt mode
  tpi.set_pc_line(0, false);
  CHECK((tpi.irq_latch() & 1) != 0);
  tpi.write(2, 0xFE);  // bit 0 clear clears the latched event
  CHECK((tpi.irq_latch() & 1) == 0);
  tpi.read(7);  // clear AIR/IRQ
  // CR: CA manual low (bits 5:4 = 10), CB manual high (bits 7:6 = 11)
  tpi.write(6, 0xE1);
  CHECK_FALSE(ca);
  CHECK(cb);
  CHECK(ca_calls >= 1);
  CHECK(cb_calls >= 1);
  tpi.write(6, 0xB1);  // CA manual high (11), CB manual low (10)
  CHECK(ca);
  CHECK_FALSE(cb);
}
