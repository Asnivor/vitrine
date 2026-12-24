// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/im6402/im6402.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Im6402;

TEST_CASE("IM6402: a character takes its bits, and another waits behind it", "[im6402]") {
  Im6402 uart;
  uart.write_control(0x1C); // eight bits, no parity, one stop
  CHECK(uart.character_clocks() == 160);
  uart.run_to(1000);
  uart.write_data('A');
  CHECK(uart.buffer_empty());
  uart.write_data('B');
  CHECK_FALSE(uart.buffer_empty());
  uart.run_to(1159);
  CHECK(uart.take_sent() == -1);
  uart.run_to(1160);
  CHECK(uart.take_sent() == 'A');
  CHECK(uart.buffer_empty());
  uart.run_to(1320);
  CHECK(uart.take_sent() == 'B');
  CHECK(uart.take_sent() == -1);
}

TEST_CASE("IM6402: the character's length by its pins", "[im6402]") {
  Im6402 uart;
  uart.write_control(0x13); // seven bits, even parity, two stops
  CHECK(uart.character_clocks() == 176);
  uart.write_control(0x05); // five bits, no parity, one stop and a half
  CHECK(uart.character_clocks() == 120);
  uart.receive(0xFF);
  CHECK(uart.read_data() == 0x1F);
}

TEST_CASE("IM6402: what arrives waits to be read", "[im6402]") {
  Im6402 uart;
  uart.receive('X');
  CHECK(uart.data_ready());
  CHECK_FALSE(uart.overrun());
  uart.receive('Y');
  CHECK(uart.overrun());
  CHECK(uart.read_data() == 'Y');
  CHECK_FALSE(uart.data_ready());
}
