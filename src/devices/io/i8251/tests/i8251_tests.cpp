// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8251/i8251.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::I8251;

TEST_CASE("The 8251 sends a character in its own time", "[devices][i8251]") {
  I8251 serial;
  serial.reset();
  serial.write_control(0x4E); // 8 bits, no parity, one stop bit, a clock of 16
  CHECK_FALSE(serial.transmit_ready());
  serial.write_control(0x37);
  CHECK(serial.transmit_ready());
  serial.write_data('A');
  serial.write_data('B');
  CHECK((serial.status() & I8251::kTransmitReady) == 0);
  CHECK(serial.next_event() == 160);
  serial.run_to(159);
  CHECK(serial.take_sent() == -1);
  serial.run_to(160);
  CHECK(serial.take_sent() == 'A');
  CHECK((serial.status() & I8251::kTransmitReady) != 0);
  CHECK((serial.status() & I8251::kTransmitEmpty) == 0);
  serial.run_to(320);
  CHECK(serial.take_sent() == 'B');
  CHECK((serial.status() & I8251::kTransmitEmpty) != 0);
}

TEST_CASE("The 8251 says how its mode lays out a character", "[devices][i8251]") {
  I8251 serial;
  serial.reset();
  serial.write_control(0x4E); // a clock of 16, 8 bits, no parity
  CHECK(serial.clocks_per_bit() == 16);
  CHECK(serial.data_bits() == 8);
  CHECK_FALSE(serial.parity());
  serial.write_control(0x40); // reset
  serial.write_control(0x5B); // a clock of 64, 7 bits, parity
  CHECK(serial.clocks_per_bit() == 64);
  CHECK(serial.data_bits() == 7);
  CHECK(serial.parity());
}

TEST_CASE("The 8251 receives, and says when it was too late", "[devices][i8251]") {
  I8251 serial;
  serial.reset();
  serial.receive(1);
  CHECK_FALSE(serial.receive_ready());
  serial.write_control(0x5E);
  serial.write_control(0x14);
  serial.receive(0x1D);
  CHECK(serial.receive_ready());
  CHECK(serial.read_data() == 0x1D);
  CHECK_FALSE(serial.receive_ready());
  serial.receive(1);
  serial.receive(2);
  CHECK((serial.status() & I8251::kOverrun) != 0);
  CHECK(serial.read_data() == 2);
  serial.write_control(0x14);
  CHECK((serial.status() & I8251::kOverrun) == 0);
  serial.receive(4, true);
  CHECK((serial.status() & I8251::kFramingError) != 0);
  CHECK(serial.read_data() == 4);
  serial.write_control(0x14);
  CHECK((serial.status() & I8251::kFramingError) == 0);
  serial.write_control(0x40);
  serial.receive(3);
  CHECK_FALSE(serial.receive_ready());
}

TEST_CASE("The 8251's line has the character's bits, the lowest first", "[devices][i8251]") {
  I8251 serial;
  serial.reset();
  serial.write_control(0xFD); // 8 bits, even parity, two stop bits, a clock of 1
  serial.write_control(0x01);
  CHECK(serial.transmit_line());
  serial.write_data(0xC4);
  constexpr bool kLine[] = {false, false, false, true, false, false, false, true, true, true, true, true, true};
  for (int clock = 0; clock < 13; ++clock) {
    INFO("clock " << clock);
    serial.run_to(clock);
    CHECK(serial.transmit_line() == kLine[clock]);
  }
  serial.write_control(0x09);
  CHECK_FALSE(serial.transmit_line()); // a break
}

TEST_CASE("The 8251 finds characters on its line", "[devices][i8251]") {
  I8251 serial;
  serial.reset();
  serial.write_control(0x5D); // 8 bits, odd parity, a stop bit, a clock of 1
  serial.write_control(0x04);
  const auto send = [&](int bits, int count) {
    for (int bit = 0; bit < count; ++bit) {
      serial.receive_clock((bits >> bit & 1) != 0);
    }
  };
  send(0b11, 2);
  send(0b1'1'11000100'0, 11); // C4 has three ones, so its parity bit is 0
  CHECK(serial.receive_ready());
  CHECK((serial.status() & I8251::kParityError) != 0);
  CHECK(serial.read_data() == 0xC4);
  serial.write_control(0x14);
  send(0b1'0'11000100'0, 11);
  CHECK((serial.status() & (I8251::kParityError | I8251::kFramingError)) == 0);
  CHECK(serial.read_data() == 0xC4);
  send(0b0'0'11000100'0, 11); // no stop bit
  CHECK((serial.status() & I8251::kFramingError) != 0);
}
