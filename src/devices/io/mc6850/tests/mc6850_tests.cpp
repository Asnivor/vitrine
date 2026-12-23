// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6850/mc6850.h"

#include <catch2/catch_test_macros.hpp>

namespace {

using vitrine::devices::Mc6850;

void receive_byte(Mc6850& acia, std::uint8_t byte) {
  acia.receive_bit(false); // start
  for (int bit = 0; bit < 8; ++bit) {
    acia.receive_bit(((byte >> bit) & 1) != 0);
  }
  acia.receive_bit(true); // stop
}

void receive_byte64(Mc6850& acia, std::uint8_t byte) {
  acia.receive_bit(false);
  acia.receive_bit(false);
  acia.receive_bit(false);
  acia.receive_bit(false);
  for (int bit = 0; bit < 8; ++bit) {
    for (int sample = 0; sample < 4; ++sample) {
      acia.receive_bit(((byte >> bit) & 1) != 0);
    }
  }
  for (int sample = 0; sample < 4; ++sample) {
    acia.receive_bit(true);
  }
}

} // namespace

TEST_CASE("MC6850: status, transmit and reset", "[mc6850]") {
  Mc6850 acia;

  CHECK((acia.read(0) & 0x02) != 0); // TDRE
  acia.write(1, 0xA5);
  CHECK(acia.transmit_ready()); // a byte is waiting to be sent: TDRE is clear
  CHECK((acia.read(0) & 0x02) == 0);
  CHECK(acia.transmit() == 0xA5);
  CHECK(!acia.transmit_ready());
  CHECK((acia.read(0) & 0x02) != 0);

  acia.set_cts(true);
  CHECK((acia.read(0) & 0x08) != 0);
  CHECK((acia.read(0) & 0x02) == 0); // CTS inhibits TDRE

  acia.set_dcd(true);
  CHECK((acia.read(0) & 0x04) != 0);
  acia.write(0, 0x03); // master reset
  CHECK(acia.control() == 0);
  CHECK((acia.read(0) & 0x02) == 0); // CTS is still high, so TDRE stays held off
  CHECK((acia.read(0) & 0x04) != 0); // reset does not change DCD
  CHECK((acia.read(0) & 0x08) != 0); // reset does not change CTS
}

TEST_CASE("MC6850: receive flags, reading and overrun", "[mc6850]") {
  Mc6850 acia;
  receive_byte(acia, 0x5A);

  CHECK((acia.read(0) & 0x01) != 0); // RDRF
  CHECK(acia.read(1) == 0x5A);
  CHECK((acia.read(0) & 0x01) == 0);

  receive_byte(acia, 0x12);
  receive_byte(acia, 0x34);
  CHECK((acia.read(0) & 0x01) != 0);
  CHECK(acia.read(1) == 0x12);
  CHECK((acia.read(0) & 0x20) != 0); // overrun appears after the first byte is read
  CHECK(acia.read(1) == 0x12);
  CHECK((acia.read(0) & 0x20) == 0);

  acia.write(0, 0x03);
  acia.write(0, 0x10); // 8 data bits, no parity
  acia.receive_bit(false);
  acia.receive_bit(true);
  acia.receive_bit(true);
  acia.receive_bit(true);
  acia.receive_bit(false);
  acia.receive_bit(true);
  acia.receive_bit(false);
  acia.receive_bit(true);
  acia.receive_bit(false);
  acia.receive_bit(true);
  CHECK((acia.read(0) & 0x01) != 0);
  CHECK(acia.read(1) == 0x57); // the bits after the start bit, least significant first
  CHECK((acia.read(0) & 0x10) == 0);
}

TEST_CASE("MC6850: framing and parity errors", "[mc6850]") {
  Mc6850 acia;

  acia.write(0, 0x10); // 8 data bits, no parity
  acia.receive_bit(false);
  for (int bit = 0; bit < 8; ++bit) {
    acia.receive_bit(false);
  }
  acia.receive_bit(false); // missing stop bit
  CHECK((acia.read(0) & 0x10) != 0);

  acia.write(0, 0x03);
  acia.write(0, 0x1C); // 8 data bits, even parity
  acia.receive_bit(false);
  for (int bit = 0; bit < 8; ++bit) {
    acia.receive_bit(((0x55 >> bit) & 1) != 0);
  }
  acia.receive_bit(false); // bad parity bit for four set data bits
  acia.receive_bit(true);
  CHECK((acia.read(0) & 0x40) != 0);
}

TEST_CASE("MC6850: DCD, receive interrupts, RTS and /64 receive", "[mc6850]") {
  Mc6850 acia;
  acia.write(0, 0x80); // receive interrupts enabled
  acia.set_dcd(true);
  CHECK(acia.irq());

  acia.read(1); // data read unlatches DCD and RDRF
  CHECK(!acia.irq());

  acia.write(0, 0x82); // /64, receive interrupts enabled
  receive_byte64(acia, 0x69);
  CHECK((acia.read(0) & 0x01) != 0);
  CHECK(acia.read(1) == 0x69);

  // Its time comes from each start bit, wherever that falls: a byte sent a little fast or slow, its edges falling
  // anywhere between two looks, arrives whole all the same.
  acia.write(0, 0x16); // /64, eight bits, no parity, one stop bit
  for (const int cell : {390, 400, 410}) { // hundredths of a look in each bit
    for (int offset = 0; offset < 400; offset += 50) {
      for (const int byte : {0x00, 0x80, 0xFF, 0x7F, 0xA5}) {
        CAPTURE(cell, offset, byte);
        const int line = byte << 1 | 0x200;
        for (int at = -offset; at < 12 * cell; at += 100) {
          const int bit = at / cell;
          acia.receive_bit(at < 0 || bit >= 10 || (line >> bit & 1) != 0);
        }
        CHECK((acia.read(0) & 0x71) == 0x01); // whole: no framing error, overrun or bad parity
        CHECK(acia.read(1) == byte);
      }
    }
  }
  // a start bit seen only once is noise
  acia.receive_bit(false);
  for (int look = 0; look < 48; ++look) {
    acia.receive_bit(true);
  }
  CHECK((acia.read(0) & 0x01) == 0);

  acia.write(0, 0x20); // RTS low with TDRE, no transmit interrupt enable
  CHECK(acia.rts());
  receive_byte(acia, 0x33);
  CHECK(!acia.rts());

  acia.write(0, 0x40); // RTS high
  CHECK(!acia.rts());
}
