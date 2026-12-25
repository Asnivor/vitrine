// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Z80 PIO: the four modes, the ready/strobe handshake and the daisy-chain interrupt (vector, IEO, RETI).

#include "devices/io/z80pio/z80pio.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Z80Pio;

namespace {
std::uint8_t g_out_a = 0, g_out_b = 0;
std::uint8_t g_in_a = 0, g_in_b = 0;
bool g_int = false, g_ardy = false, g_brdy = false;
int g_out_a_hits = 0;
} // namespace

TEST_CASE("Z80 PIO: output mode drives the pins and raises ready", "[z80pio]") {
  Z80Pio pio;
  pio.out_pa = [](std::uint8_t v) {
    g_out_a = v;
    ++g_out_a_hits;
  };
  pio.out_ardy = [](bool v) { g_ardy = v; };
  g_out_a_hits = 0;
  g_ardy = false;
  // the standard order: bit 1 selects the control register, bit 0 the port (B/A)
  pio.write(2, 0x0F); // mode output
  CHECK(pio.mode_a() == 0);
  CHECK(g_ardy);
  pio.write(0, 0x5A); // data A
  CHECK(g_out_a == 0x5A);
  CHECK(pio.rdy_a());
  CHECK(g_out_a_hits >= 2); // the mode's own drive and the data
  CHECK(pio.read(0) == 0x5A);
  // bit control: the IOR sets the output bits, the rest are inputs
  pio.write(2, 0xCF); // mode bit control
  pio.write(2, 0xF0); // IOR
  g_in_a = 0x0A;
  pio.in_pa = [] { return g_in_a; };
  CHECK(pio.read(0) == 0x0A);
  pio.write(0, 0x0F); // data: the low four output bits
  CHECK(g_out_a == 0xFF);
}

TEST_CASE("Z80 PIO: input mode reads the pins and strobes", "[z80pio]") {
  Z80Pio pio;
  pio.in_pb = [] { return static_cast<std::uint8_t>(0x3C); };
  pio.out_brdy = [](bool v) { g_brdy = v; };
  g_brdy = false;
  pio.write(2 | 1, 0x4F); // (bit 0 selects the port) control B: mode input
  CHECK(pio.mode_b() == 1);
  CHECK(pio.read_alt(0x02) == 0x3C); // data B, alternate order (bit 1 B/A, bit 0 control/D)
  CHECK(g_brdy);
}

TEST_CASE("Z80 PIO: the daisy chain acknowledges a port's vector and waits for RETI", "[z80pio]") {
  Z80Pio pio;
  pio.int_callback = [](bool v) { g_int = v; };
  g_int = false;
  pio.read(2); // no side effect: the vector is written next
  pio.write(2, 0x40); // port A's vector (bit 0 clear)
  pio.write(2, 0x87); // interrupt control: enabled, no mask
  pio.write(2, 0x0F); // output mode
  pio.write(2, 0x0F); // (again: the mode word)
  // a rising edge on the strobe with the port ready asks for an interrupt
  pio.strobe_a(true);
  CHECK(g_int);
  CHECK(pio.interrupt_request());
  CHECK(pio.ieo(true));
  CHECK(pio.vector_peek() == 0x40);
  CHECK(pio.acknowledge() == 0x40);
  CHECK_FALSE(pio.interrupt_request()); // in service
  CHECK_FALSE(pio.ieo(true));
  CHECK_FALSE(g_int);
  pio.reti();
  CHECK(pio.ieo(true));
  CHECK_FALSE(pio.in_service());
}

TEST_CASE("Z80 PIO: the control register reads the interrupt words", "[z80pio]") {
  Z80Pio pio;
  pio.write_alt(0x01, 0x00); // (bit 0: the control register in the alternate order)
  pio.write_alt(0x01, 0x83); // port A: enabled, bit-3 set
  pio.write_alt(0x03, 0x40); // port B: a vector (bit 0 clear), so not a control word
  CHECK(pio.control_read() == 0x80);
  pio.write_alt(0x03, 0xC7); // port B: enabled
  CHECK(pio.control_read() == 0x8C);
}

TEST_CASE("Z80 PIO: port A's pins interrupt in bit control mode", "[z80pio][abc80]") {
  Z80Pio pio;
  pio.write_alt(1, 0x34);  // the vector
  pio.write_alt(1, 0xCF);  // bit control
  pio.write_alt(1, 0xFF);  // all inputs
  pio.write_alt(1, 0xB7);  // interrupts on, any bit, high, a mask follows
  pio.write_alt(1, 0x7F);  // bit 7 alone
  pio.port_a_write(0x41);
  CHECK_FALSE(pio.interrupt_request());
  pio.port_a_write(0xC1);
  REQUIRE(pio.interrupt_request());
  CHECK(pio.acknowledge() == 0x34);
  pio.reti();
  pio.port_a_write(0xC1); // still high: no new edge
  CHECK_FALSE(pio.interrupt_request());
}

TEST_CASE("Z80 PIO: strobes in output mode without new data interrupt only where asked", "[z80pio]") {
  for (const bool always : {false, true}) {
    Z80Pio pio;
    pio.strobes_without_ready = always;
    pio.write(2, 0x0A); // the vector
    pio.write(2, 0x87); // interrupts on
    pio.write(2, 0x0F); // output mode
    pio.strobe_a(true);
    CHECK(pio.interrupt_request());
    CHECK(pio.acknowledge() == 0x0A);
    pio.reti();
    pio.strobe_a(false);
    pio.strobe_a(true);
    CHECK(pio.interrupt_request() == always);
  }
}

TEST_CASE("Z80 PIO: a port whose interrupts are off doesn't answer for the other", "[z80pio]") {
  Z80Pio pio;
  pio.strobes_without_ready = true;
  pio.write_alt(1, 0x0F); // both are outputs
  pio.write_alt(3, 0x0F);
  pio.write_alt(3, 0x10); // port B's vector
  pio.write_alt(3, 0x87); // and its interrupts on
  pio.strobe_a(false);
  pio.strobe_a(true);
  CHECK_FALSE(pio.interrupt_request());
  pio.strobe_b(false);
  pio.strobe_b(true);
  REQUIRE(pio.interrupt_request());
  CHECK(pio.acknowledge() == 0x10);
}
