// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/via6522/via6522.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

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

TEST_CASE("Via6522: skipping its quiet cycles gives what running them does", "[via6522]") {
  Via6522 run;
  Via6522 skipped;
  for (Via6522* via : {&run, &skipped}) {
    via->a.c1 = via->a.c2 = via->b.c1 = via->b.c2 = 1;
    via->write(11, 0x40); // T1 goes round by itself
    via->write(14, 0x80 | Via6522::kT1 | Via6522::kT2);
    via->write(4, 200);
    via->write(5, 1);
    via->write(8, 77);
    via->write(9, 2);
  }
  Clock one{run};
  Clock other{skipped};
  int passed = 0;
  int most = 0;
  while (passed < 5000) {
    one.us();
    other.us();
    ++passed;
    const int quiet = skipped.quiet_cycles();
    most = std::max(most, quiet);
    for (int i = 0; i < quiet; ++i) {
      one.us();
      REQUIRE(run.ifr == skipped.ifr); // nothing happens in them
    }
    skipped.skip(quiet);
    passed += quiet;
    REQUIRE(run.t1() == skipped.t1());
    REQUIRE(run.peek(8) == skipped.peek(8));
    REQUIRE(run.peek(9) == skipped.peek(9));
    REQUIRE(run.ifr == skipped.ifr);
    if (passed > 2000 && passed < 2500) {
      static_cast<void>(run.read(4));
      static_cast<void>(skipped.read(4));
    }
  }
  CHECK(most > 400);
}

TEST_CASE("Via6522: resting while its lines are held gives what running it does", "[via6522]") {
  Via6522 run;
  Via6522 rested;
  for (Via6522* via : {&run, &rested}) {
    via->set_shift_register(true);
    via->set_external_shift_clock(true);
    via->write(11, 0x4C); // T1 goes round by itself, the shift register takes bits by CB1
    via->write(12, 0x06); // CA2 in, for a rising edge; CB2 in, for a falling one
    via->write(14, 0xFF);
    via->write(4, 90);
    via->write(5, 1);
    via->write(8, 77);
    via->write(9, 2);
  }
  // The four lines, which stay as they are for 37 cycles at a time.
  const auto lines_at = [](int cycle) { return (cycle / 37) * 5 & 15; };
  const auto drive = [](Via6522& via, int lines) {
    via.a.c1 = static_cast<std::uint8_t>(lines & 1);
    via.a.c2 = static_cast<std::uint8_t>(lines >> 1 & 1);
    via.b.c1 = static_cast<std::uint8_t>(lines >> 2 & 1);
    via.b.c2 = static_cast<std::uint8_t>(lines >> 3 & 1);
  };
  int rest = 0;
  int before = -1;
  int rests = 0;
  for (int cycle = 0; cycle < 20'000; ++cycle) {
    const int lines = lines_at(cycle);
    static_cast<void>(run.phi2_leading());
    drive(run, lines);
    static_cast<void>(run.phi2_trailing());
    if (rest > 0 && lines == before) {
      --rest;
      ++rests;
      rested.skip(1);
    } else {
      static_cast<void>(rested.phi2_leading());
      drive(rested, lines);
      static_cast<void>(rested.phi2_trailing());
      rest = rested.held_cycles();
    }
    before = lines;
    REQUIRE(run.ifr == rested.ifr);
    REQUIRE(run.t1() == rested.t1());
    REQUIRE(run.t2() == rested.t2());
    REQUIRE(run.peek(10) == rested.peek(10));
    if (cycle % 411 == 0) {
      REQUIRE(run.read(10) == rested.read(10));
      REQUIRE(run.read(1) == rested.read(1));
      REQUIRE(run.read(4) == rested.read(4));
      rest = 0;
    }
  }
  CHECK(rests > 15'000);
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

// The shift register's shifting (opt-in, the VIC-20's): VICE's model, which passes VICE's via_sr tests on the
// VIC-20 (the cycle-exact checks are those, run by the VIC-20 core's harness).
TEST_CASE("Via6522: the shift register shifts out under phi2, then flags SR", "[via6522]") {
  Via6522 via;
  via.set_shift_register(true);
  Clock c{via};
  via.write(11, 0x18);  // shift out under phi2
  via.write(10, 0x81);
  c.trailing();
  int cycles = 0;
  int cb2_rises = 0;
  int last = via.b.c2;
  while ((via.ifr & Via6522::kSr) == 0 && cycles < 100) {
    c.us();
    ++cycles;
    cb2_rises += via.b.c2 != 0 && last == 0 ? 1 : 0;
    last = via.b.c2;
  }
  CHECK(cycles >= 16);
  CHECK(cycles <= 18);
  CHECK(via.read(10) == 0x81);  // eight shifts round: the byte back
  CHECK(cb2_rises >= 1);        // its 1s went out on CB2
  CHECK((via.ifr & Via6522::kSr) == 0);  // (the read cleared the flag)
}

TEST_CASE("Via6522: the shift register under T2 shifts a half-bit each time T2's low byte runs out", "[via6522]") {
  Via6522 via;
  via.set_shift_register(true);
  Clock c{via};
  via.write(8, 2);      // T2's latch low: a period of 2 + 2 cycles
  via.write(9, 0);
  via.write(11, 0x14);  // shift out under T2
  via.write(10, 0xFF);
  c.trailing();
  int cycles = 0;
  while ((via.ifr & Via6522::kSr) == 0 && cycles < 200) {
    c.us();
    ++cycles;
  }
  CHECK(cycles >= 16 * 4 - 4);
  CHECK(cycles <= 16 * 4 + 4);
}

TEST_CASE("Via6522: with the shift register off (b2's model) it only holds what is written", "[via6522]") {
  Via6522 via;
  Clock c{via};
  via.write(11, 0x18);
  via.write(10, 0x81);
  for (int i = 0; i < 40; ++i) {
    c.us();
  }
  CHECK(via.read(10) == 0x81);
  CHECK((via.ifr & Via6522::kSr) == 0);
}

TEST_CASE("Via6522: PB7 goes high as ACR bit 7 is set (opt-in)", "[via6522]") {
  Via6522 via;
  via.set_pb7_high_on_acr(true);
  via.write(2, 0x80);  // PB7 an output
  via.write(0, 0x00);
  via.write(11, 0x80);
  CHECK(via.pb7());
  via.write(5, 0x01);  // starting T1 takes it low
  CHECK_FALSE(via.pb7());
}

TEST_CASE("Via6522: the shift register under a clock on CB1 takes and sends a byte (opt-in)", "[via6522]") {
  constexpr int kShiftIn = 0x0C;
  constexpr int kShiftOut = 0x1C;
  constexpr int kHalfBit = 5;
  Via6522 via;
  via.set_shift_register(true);
  via.set_external_shift_clock(true);
  // A clock pulse, low then high, with a level on CB2 from outside.
  const auto pulse = [&](bool data) {
    int sent = 0;
    for (const bool high : {false, true}) {
      for (int cycle = 0; cycle < kHalfBit; ++cycle) {
        via.phi2_leading();
        via.b.c1 = high ? 1 : 0;
        if (!data) {
          via.b.c2 = 0;
        }
        via.phi2_trailing();
      }
      sent = via.b.c2;
    }
    return sent;
  };
  pulse(true);
  via.write(11, kShiftIn);
  via.read(10);
  constexpr int kByte = 0x7B;
  for (int bit = 7; bit >= 0; --bit) {
    CHECK((via.ifr & Via6522::kSr) == 0);
    pulse(((kByte >> bit) & 1) != 0);
  }
  CHECK((via.ifr & Via6522::kSr) != 0);
  CHECK(via.read(10) == kByte);
  CHECK((via.ifr & Via6522::kSr) == 0);

  via.write(11, kShiftOut);
  via.write(10, kByte);
  int sent = 0;
  for (int bit = 0; bit < 8; ++bit) {
    CHECK((via.ifr & Via6522::kSr) == 0);
    sent = (sent << 1) | pulse(true);
  }
  CHECK(sent == kByte);
  CHECK((via.ifr & Via6522::kSr) != 0);

  // The flag comes with the last clock's rise: a program that then turns the register round misses no bit and gets none
  // too many.
  const auto level = [&](bool high) {
    for (int cycle = 0; cycle < kHalfBit; ++cycle) {
      via.phi2_leading();
      via.b.c1 = high ? 1 : 0;
      via.phi2_trailing();
    }
  };
  via.write(10, kByte);
  for (int bit = 0; bit < 7; ++bit) {
    pulse(true);
  }
  level(false);
  CHECK((via.ifr & Via6522::kSr) == 0);
  level(true);
  CHECK((via.ifr & Via6522::kSr) != 0);
}

TEST_CASE("Via6522: the handshake output ends at CA1's active edge when asked to", "[via6522]") {
  constexpr int kPcr = 12;
  constexpr std::uint8_t kHandshakeOnRise = 0x09;
  for (const bool edge : {false, true}) {
    Via6522 via;
    Clock c{via};
    via.set_edge_handshake(edge);
    via.reset();  // which keeps it
    via.a.c1 = 0;
    c.us();
    via.write(kPcr, kHandshakeOnRise);
    via.read(1);
    CHECK(via.a.c2 == 0);
    via.a.c1 = 0;  // held low: each cycle lets the line go high again
    c.us();
    CHECK(via.a.c2 == (edge ? 0 : 1));
    via.a.c1 = 1;
    c.us();
    CHECK(via.a.c2 == 1);
    CHECK((via.ifr & Via6522::kCa1) != 0);
    via.a.c1 = 0;
    c.us();
    via.read(1);
    CHECK(via.a.c2 == 0);
  }
}
