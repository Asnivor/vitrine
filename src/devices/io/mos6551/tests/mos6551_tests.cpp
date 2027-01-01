// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mos6551/mos6551.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Mos6551;

TEST_CASE("MOS6551: status and register reads", "[mos6551]") {
  Mos6551 acia;
  CHECK(acia.peek(0) == 0);
  CHECK(acia.peek(1) == 0x10); // TDRE
  CHECK(acia.peek(2) == 0);
  CHECK(acia.peek(3) == 0);
  CHECK(acia.read(0) == 0);
  CHECK(acia.read(1) == 0x10);
  CHECK(acia.read(2) == 0);
  CHECK(acia.read(3) == 0);
}

TEST_CASE("MOS6551: command, control and programmed reset", "[mos6551]") {
  Mos6551 acia;
  acia.write(2, 0xA5);
  acia.write(3, 0x5A);
  CHECK(acia.peek(2) == 0xA5);
  CHECK(acia.peek(3) == 0x5A);

  acia.write(1, 0xFF); // status write performs a programmed reset
  CHECK(acia.peek(2) == 0xA2); // bits 0-4 to 00010, bits 5-7 kept (the datasheet's programmed reset)
  CHECK(acia.peek(3) == 0x5A);
  CHECK(acia.peek(1) == 0x10);
}

TEST_CASE("MOS6551: transmit queue and IRQ status", "[mos6551]") {
  Mos6551 acia;
  acia.write(0, 0x11);
  acia.write(0, 0x22);
  REQUIRE(acia.sent.size() == 2);
  CHECK(acia.sent[0] == 0x11);
  CHECK(acia.sent[1] == 0x22);
  acia.write(2, 0x80);
  acia.write(0, 0x33);
  CHECK(acia.sent.size() == 3);
  CHECK(acia.sent.back() == 0x33);
  CHECK((acia.read(1) & 0x80) == 0);

  acia.reset();
  CHECK(acia.peek(1) == 0x10);
  CHECK(acia.peek(2) == 0);
  CHECK(acia.peek(3) == 0);
}

TEST_CASE("MOS6551: a received character, its interrupt and an overrun", "[mos6551]") {
  Mos6551 acia;
  acia.receive(0x41); // DTR is off: the receiver is too
  CHECK(!acia.receive_full());
  acia.write(2, 0x09); // DTR on, the receiver's interrupt on
  acia.receive(0x41);
  CHECK(acia.receive_full());
  CHECK(acia.irq());
  acia.receive(0x42); // lost
  CHECK(acia.read(1) == 0x9C); // interrupt, transmit empty, receive full, overrun
  CHECK(!acia.irq());
  CHECK(acia.read(0) == 0x41);
  CHECK(acia.read(1) == 0x10);
  acia.write(2, 0x0B); // the receiver's interrupt off
  acia.receive(0x43);
  CHECK(!acia.irq());
  CHECK(acia.read(0) == 0x43);
}

TEST_CASE("MOS6551: the modem lines", "[mos6551]") {
  Mos6551 acia;
  acia.set_dcd(true);
  acia.set_dsr(true);
  acia.set_cts(true);
  CHECK(acia.dcd());
  CHECK(acia.dsr());
  CHECK(acia.cts());
  CHECK((acia.peek(1) & 0x60) == 0x60);
  acia.set_dcd(false);
  acia.set_dsr(false);
  acia.set_cts(false);
  CHECK_FALSE(acia.dcd());
  CHECK_FALSE(acia.dsr());
  CHECK_FALSE(acia.cts());
  CHECK((acia.peek(1) & 0x60) == 0);
}
