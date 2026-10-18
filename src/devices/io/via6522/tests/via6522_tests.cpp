// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/via6522/via6522.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Via6522;

namespace {

// A machine's microsecond: a 1 MHz device's access lands in the cycle of the trailing edge (the BBC
// stretches the CPU to it), before the edge; the leading edge comes half a microsecond later.
struct Clock {
  Via6522& via;
  bool trailing() { return via.phi2_trailing(); }
  bool leading() { return via.phi2_leading(); }
  void us() {
    leading();
    trailing();
  }
};

} // namespace

TEST_CASE("Via6522: T1 one-shot times out N + 1.5 microseconds after the write", "[via6522]") {
  Via6522 via;
  Clock c{via};
  via.write(14, 0x80 | Via6522::kT1);  // enable T1's interrupt
  via.write(4, 10);
  via.write(5, 0);  // start: N = 10
  c.trailing();     // the write completes; T1 loads
  CHECK(via.t1() == 10);
  int halves = 0;
  while ((via.ifr & Via6522::kT1) == 0 && halves < 100) {
    c.leading();
    ++halves;
    if ((via.ifr & Via6522::kT1) != 0) {
      break;
    }
    c.trailing();
    ++halves;
  }
  // 10 down to 0 and to &FFFF (11 trailing edges), then the leading edge raises the flag
  CHECK(halves == 23);
  CHECK(via.irq());
  // a read in the microsecond the flag rises leaves it (b2's V.TIMERS); the next one clears it
  via.read(4);
  CHECK((via.ifr & Via6522::kT1) != 0);
  c.trailing();
  via.read(4);
  CHECK((via.ifr & Via6522::kT1) == 0);
  // one-shot: no second interrupt
  for (int i = 0; i < 200; ++i) {
    c.us();
  }
  CHECK((via.ifr & Via6522::kT1) == 0);
}

TEST_CASE("Via6522: T1 free-running reloads every N + 2 microseconds and toggles PB7", "[via6522]") {
  Via6522 via;
  Clock c{via};
  via.write(11, 0xC0);  // continuous, PB7 output
  via.write(4, 5);
  via.write(5, 0);
  c.trailing();
  std::vector<int> times;
  for (int t = 0; t < 40; ++t) {
    c.leading();
    if ((via.ifr & Via6522::kT1) != 0) {
      times.push_back(t);
      via.write(13, Via6522::kT1);
    }
    c.trailing();
  }
  REQUIRE(times.size() >= 3);
  CHECK(times[1] - times[0] == 7);
  CHECK(times[2] - times[1] == 7);
  // PB7 follows T1: toggled once per timeout
  CHECK(((via.read(0) & 0x80) != 0) == (times.size() % 2 == 1));
}

TEST_CASE("Via6522: IFR, IER and CA1's active edge", "[via6522]") {
  Via6522 via;
  Clock c{via};
  via.write(14, 0x80 | Via6522::kCa1);
  CHECK(via.read(14) == (0x80 | Via6522::kCa1));
  via.write(12, 0x01);  // CA1 rising edge
  via.a.c1 = 0;
  c.trailing();         // (c1 goes back high after each edge unless held low)
  via.a.c1 = 0;
  c.trailing();
  CHECK((via.ifr & Via6522::kCa1) == 0);
  c.trailing();  // the line rises
  CHECK((via.ifr & Via6522::kCa1) != 0);
  CHECK((via.read(13) & 0x80) != 0);
  via.read(1);  // reading IRA clears it
  CHECK((via.ifr & Via6522::kCa1) == 0);
  via.write(14, Via6522::kCa1);  // disable
  CHECK(via.read(14) == 0x80);
}

TEST_CASE("Via6522: port B reads outputs from ORB and inputs from the pins", "[via6522]") {
  Via6522 via;
  Clock c{via};
  via.write(2, 0x0F);  // low nibble out
  via.write(0, 0xA5);
  c.trailing();
  CHECK(via.b.p == 0xF5);  // inputs pulled high
  via.b.p &= 0x7F;         // something pulls PB7 low
  CHECK(via.read(0) == 0x75);
}
