// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Z80 DART against Zilog's description: a character's time on the line, the transmit buffer, receiving,
// the interrupt vector with "status affects vector", and the daisy chain.

#include "devices/io/z80dart/z80dart.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using vitrine::devices::Z80Dart;

namespace {

struct Line {
  std::vector<int> sent;
};

void setup(Z80Dart& d, Line& line) {
  d.set_transmit_listener(
      [](void* c, int channel, std::uint8_t b) { static_cast<Line*>(c)->sent.push_back(channel * 256 + b); }, &line);
  d.write(0, true, 0x04); // WR4: x16, 1 stop bit, no parity
  d.write(0, true, 0x44);
  d.write(0, true, 0x05); // WR5: 8 bits, transmit on
  d.write(0, true, 0x68);
}

} // namespace

TEST_CASE("Z80 DART: a character takes its bits times the clock mode's pulses", "[z80dart]") {
  Z80Dart d;
  Line line;
  setup(d, line);
  CHECK((d.read(0, true) & 0x04) != 0); // the transmit buffer is empty
  d.write(0, false, 'A');
  CHECK(d.tx_busy(0));
  CHECK((d.read(0, true) & 0x04) != 0); // it went straight to the shift register
  d.write(0, false, 'B');               // the next waits in the buffer
  CHECK((d.read(0, true) & 0x04) == 0);
  for (int i = 0; i < 159; ++i) {
    d.clock(0);
  }
  CHECK(line.sent.empty());
  d.clock(0); // 10 bits x 16
  REQUIRE(line.sent.size() == 1);
  CHECK(line.sent[0] == 'A');
  for (int i = 0; i < 160; ++i) {
    d.clock(0);
  }
  REQUIRE(line.sent.size() == 2);
  CHECK(line.sent[1] == 'B');
  d.write(0, true, 0x01);
  CHECK((d.read(0, true) & 0x01) != 0); // RR1: all sent
}

TEST_CASE("Z80 DART: receiving, and the vector as the status affects it", "[z80dart]") {
  Z80Dart d;
  Line line;
  setup(d, line);
  d.write(1, true, 0x02); // WR2 (B): the vector
  d.write(1, true, 0x40);
  d.write(1, true, 0x01); // WR1 (B): status affects vector
  d.write(1, true, 0x04);
  d.write(0, true, 0x03); // WR3 (A): receive on
  d.write(0, true, 0xC1);
  d.write(0, true, 0x01); // WR1 (A): receive interrupts on every character, transmit interrupts
  d.write(0, true, 0x12);
  CHECK_FALSE(d.interrupt_request());
  d.receive(0, 0x55);
  REQUIRE(d.interrupt_request());
  CHECK(d.vector_peek() == (0x40 | (6 << 1))); // A's receive
  CHECK(d.acknowledge() == (0x40 | (6 << 1)));
  CHECK_FALSE(d.interrupt_request()); // in service
  CHECK(d.read(0, false) == 0x55);
  d.reti();
  CHECK_FALSE(d.interrupt_request());
  // a character sent: the buffer empty, A's transmit interrupt (code 4)
  d.write(0, false, 0x31);
  CHECK(d.interrupt_request());
  CHECK(d.vector_peek() == (0x40 | (4 << 1)));
  d.write(0, true, 0x28); // reset the transmit interrupt
  CHECK_FALSE(d.interrupt_request());
  d.write(1, true, 0x18); // a channel reset leaves the vector as it was
  CHECK(d.vector_peek() == 0x40);
  CHECK(d.read(1, true) == 0x2C); // (RR0 of B: its buffer empty; DCD and CTS active, nothing plugged in)
}

TEST_CASE("Z80 DART: its state round-trips", "[z80dart]") {
  Z80Dart a;
  Line line;
  setup(a, line);
  a.write(0, false, 'X');
  for (int i = 0; i < 50; ++i) {
    a.clock(0);
  }
  std::vector<std::byte> bytes;
  auto w = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(w);
  Z80Dart b;
  Line line2;
  b.set_transmit_listener([](void* c, int, std::uint8_t v) { static_cast<Line*>(c)->sent.push_back(v); }, &line2);
  auto r = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(r);
  for (int i = 0; i < 110; ++i) {
    b.clock(0);
  }
  REQUIRE(line2.sent.size() == 1);
  CHECK(line2.sent[0] == 'X');
}

TEST_CASE("Z80 DART: an SIO's synchronous character is eight clocks, its bits alone", "[z80dart]") {
  Z80Dart d;
  Line line;
  setup(d, line);
  d.write(0, true, 0x04);
  d.write(0, true, 0x00);
  d.write(0, false, 0xA3);
  int bits = 0;
  for (int i = 0; i < 8; ++i) {
    CHECK(line.sent.empty());
    bits |= d.synchronous_bit(0) ? 1 << i : 0;
    d.clock(0);
  }
  CHECK(bits == 0xA3);
  REQUIRE(line.sent.size() == 1);
}

TEST_CASE("Z80 DART: a channel keeps three received characters where the machine asks for it", "[z80dart]") {
  for (const bool fifo : {false, true}) {
    INFO(fifo);
    Z80Dart d;
    Line line;
    d.set_receive_fifo(fifo);
    setup(d, line);
    d.write(0, true, 1);
    d.write(0, true, 0x10); // an interrupt for every character
    d.write(0, true, 3);
    d.write(0, true, 0xC1); // the receiver on, 8 bits
    for (const char letter : std::string_view("ABC")) {
      d.receive(0, static_cast<std::uint8_t>(letter));
    }
    d.write(0, true, 1);
    CHECK(((d.read(0, true) & 0x20) != 0) == !fifo);
    if (!fifo) {
      CHECK(d.read(0, false) == 'C'); // the last one only
      CHECK((d.read(0, true) & 0x01) == 0);
      continue;
    }
    // a state in the middle keeps them
    std::vector<std::byte> bytes;
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    d.sync_state(writer);
    Z80Dart later;
    later.set_receive_fifo(true);
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    later.sync_state(reader);
    for (const char letter : {'A', 'B', 'C'}) {
      CHECK((later.read(0, true) & 0x01) != 0);
      CHECK(later.interrupt_request());
      CHECK(later.read(0, false) == letter);
    }
    CHECK((later.read(0, true) & 0x01) == 0);
    CHECK_FALSE(later.interrupt_request());
    // a fourth is one too many
    for (int i = 0; i < 3; ++i) {
      static_cast<void>(d.read(0, false));
    }
    for (const char letter : std::string_view("DEFG")) {
      d.receive(0, static_cast<std::uint8_t>(letter));
    }
    d.write(0, true, 1);
    CHECK((d.read(0, true) & 0x20) != 0);
    CHECK(d.read(0, false) == 'D');
    CHECK(d.read(0, false) == 'E');
    CHECK(d.read(0, false) == 'G');
  }
}

TEST_CASE("Z80 DART as a uPD7201: its vector's bits, its pending bit and its underrun latch", "[z80dart]") {
  Z80Dart d;
  Line line;
  d.set_upd7201(true);
  setup(d, line);
  d.write(1, true, 0x02);
  d.write(1, true, 0x40);
  d.write(1, true, 0x01); // status affects vector
  d.write(1, true, 0x04);
  d.write(0, true, 0x03);
  d.write(0, true, 0xC1);
  d.write(0, true, 0x01);
  d.write(0, true, 0x10);
  CHECK(d.vector_peek() == (0x40 | 7 << 2)); // as for an 8085, and nothing pending reads 7
  d.write(0, true, 0x02);
  d.write(0, true, 0x10); // for an 8086
  CHECK(d.vector_peek() == (0x40 | 7));
  d.receive(0, 0x55);
  CHECK(d.vector_peek() == (0x40 | 6));

  // The pending bit is as it was when the vector was read last.
  CHECK((d.read(0, true) & 0x02) == 0);
  d.write(1, true, 0x02);
  CHECK(d.read(1, true) == (0x40 | 6));
  CHECK((d.read(0, true) & 0x02) != 0);

  CHECK((d.read(0, true) & 0x40) != 0);
  d.write(0, true, 0xC0);
  CHECK((d.read(0, true) & 0x40) == 0);
}

TEST_CASE("Z80 DART: CTS holds characters back where the machine and the program want it", "[z80dart]") {
  for (const bool wanted : {false, true}) {
    Z80Dart d;
    Line line;
    d.set_auto_enables(true);
    setup(d, line);
    d.write(0, true, 0x03);
    d.write(0, true, wanted ? 0xE1 : 0xC1);
    d.set_cts(0, false);
    d.write(0, false, 'A');
    for (int i = 0; i < 200; ++i) {
      d.clock(0);
    }
    CHECK(line.sent.size() == (wanted ? 0 : 1));
    CHECK(((d.read(0, true) & 0x04) == 0) == wanted); // it is still in the buffer
    d.set_cts(0, true);
    for (int i = 0; i < 200; ++i) {
      d.clock(0);
    }
    CHECK(line.sent.size() == 1);
  }
}

TEST_CASE("Z80 DART: its ready line asks for a character to send, or to be read", "[z80dart]") {
  Z80Dart d;
  Line line;
  setup(d, line);
  CHECK_FALSE(d.ready(0));
  d.write(0, true, 0x01);
  d.write(0, true, 0xC0); // on, for sending
  CHECK(d.ready(0));
  d.write(0, false, 'A');
  d.write(0, false, 'B');
  CHECK_FALSE(d.ready(0));
  d.write(0, true, 0x03);
  d.write(0, true, 0xC1);
  d.write(0, true, 0x01);
  d.write(0, true, 0xE0); // for receiving
  CHECK_FALSE(d.ready(0));
  d.receive(0, 'C');
  CHECK(d.ready(0));
}
