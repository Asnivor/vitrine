// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/scn2661/scn2661.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Scn2661;

namespace {

constexpr int kData = 0;
constexpr int kStatus = 1;
constexpr int kMode = 2;
constexpr int kCommand = 3;

// 19200 baud, eight bits, one stop bit.
Scn2661 make_port(std::uint8_t command) {
  Scn2661 port;
  port.write(kMode, 0x4E);
  port.write(kMode, 0x3E);
  port.write(kCommand, command);
  return port;
}
constexpr int kCharacter = 256 * 10;

} // namespace

TEST_CASE("2661: a character takes its bits' time, and the next waits", "[scn2661]") {
  Scn2661 port = make_port(0x27);
  CHECK(port.transmitter_ready());
  port.write(kData, 'A');
  CHECK(port.transmitter_ready());
  port.write(kData, 'B');
  CHECK_FALSE(port.transmitter_ready());
  port.clock(kCharacter - 1);
  CHECK_FALSE(port.take_sent().has_value());
  port.clock(1);
  CHECK(port.take_sent() == 'A');
  CHECK(port.transmitter_ready());
  CHECK((port.read(kStatus) & 0x04) == 0);
  port.clock(kCharacter);
  CHECK(port.take_sent() == 'B');
  CHECK((port.read(kStatus) & 0x04) != 0); // it has run out, and says so once
  CHECK((port.read(kStatus) & 0x04) == 0);
}

TEST_CASE("2661: the mode registers take turns, and a read of the command starts them again", "[scn2661]") {
  Scn2661 port = make_port(0x27);
  CHECK(port.read(kMode) == 0x4E);
  CHECK(port.read(kCommand) == 0x27);
  CHECK(port.read(kMode) == 0x4E);
  CHECK(port.read(kMode) == 0x3E);
}

TEST_CASE("2661: receiving, an overrun, and the loopback", "[scn2661]") {
  Scn2661 port = make_port(0x27);
  port.receive('x');
  CHECK(port.receiver_ready());
  port.receive('y');
  CHECK((port.read(kStatus) & 0x12) == 0x12);
  CHECK(port.read(kData) == 'y');
  CHECK_FALSE(port.receiver_ready());

  port.write(kCommand, 0xA7);
  port.write(kData, 'L');
  port.clock(kCharacter);
  CHECK_FALSE(port.take_sent().has_value());
  CHECK(port.read(kData) == 'L');
}
