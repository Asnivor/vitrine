// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8253/i8253.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

namespace {
using vitrine::devices::I8253;

// Sample OUT after each falling edge as in Intel's mode diagrams.
std::string waveform(int mode, std::uint8_t divisor, int clocks) {
  I8253 timer;
  timer.write(3, static_cast<std::uint8_t>(0x10 | (mode << 1)));
  timer.write(0, divisor);
  timer.gate(0, true);
  std::string trace;
  for (int edge = 0; edge < clocks; ++edge) {
    timer.clock(0);
    trace += timer.output(0) ? '1' : '0';
  }
  return trace;
}

TEST_CASE("8253 mode 0 terminal count", "[i8253]") { CHECK(waveform(0, 3, 8) == "00011111"); }

TEST_CASE("8253 mode 1 retriggerable one-shot", "[i8253]") { CHECK(waveform(1, 3, 8) == "00011111"); }

TEST_CASE("8253 mode 2 rate generator", "[i8253]") { CHECK(waveform(2, 3, 8) == "11011011"); }

TEST_CASE("8253 mode 3 square wave", "[i8253]") {
  CHECK(waveform(3, 3, 8) == "11011011");
  CHECK(waveform(3, 5, 10) == "1110011100");
  CHECK(waveform(3, 4, 8) == "11001100");
}

TEST_CASE("8253 mode 3 from 1 runs the full count", "[i8253]") {
  I8253 timer;
  timer.write(3, 0x36);
  timer.write(0, 1);
  timer.write(0, 0);
  timer.gate(0, true);
  CHECK(timer.clock(0, 1 + 65536 * 3) == 3);
}

TEST_CASE("8253 mode 4 software strobe", "[i8253]") { CHECK(waveform(4, 3, 8) == "11101111"); }

TEST_CASE("8253 mode 5 hardware strobe", "[i8253]") { CHECK(waveform(5, 3, 8) == "11101111"); }

TEST_CASE("8253 BCD borrow, latch and byte order", "[i8253]") {
  I8253 timer;
  timer.write(3, 0x71); // Counter 1, pair, mode 0, decimal
  timer.write(1, 0);
  timer.write(1, 0);
  timer.gate(1, true);
  timer.clock(1, 2);
  timer.write(3, 0x40);
  timer.clock(1, 1000);
  timer.write(3, 0x40);
  CHECK(timer.read(1) == 0x99);
  CHECK(timer.read(1) == 0x99);
  CHECK(timer.read(1) == 0x99);
  CHECK(timer.read(1) == 0x89);
  timer.write(3, 0xa0); // Counter 2, MSB only
  timer.write(2, 2);
  timer.gate(2, true);
  timer.clock(2, 2);
  CHECK(timer.read(2) == 1);
}

TEST_CASE("8253 one-shot restarts on GATE and runs with GATE low", "[i8253]") {
  I8253 timer;
  timer.write(3, 0x12);
  timer.write(0, 3);
  timer.clock(0, 6);
  REQUIRE(timer.output(0));
  for (int trigger = 0; trigger < 2; ++trigger) {
    timer.gate(0, true);
    timer.gate(0, false);
    timer.clock(0, 3);
    CHECK_FALSE(timer.output(0));
  }
  timer.clock(0);
  CHECK(timer.output(0));
}
TEST_CASE("8253 rate reload waits for terminal count and GATE restarts it", "[i8253]") {
  I8253 timer;
  timer.write(3, 0x14); // LSB only, mode 2
  timer.write(0, 5);
  timer.gate(0, true);
  timer.clock(0, 2);
  timer.write(0, 3);
  CHECK(timer.read(0) == 4);
  CHECK(timer.clock(0, 3) == 1);
  REQUIRE_FALSE(timer.output(0));
  timer.gate(0, false);
  CHECK(timer.output(0));
  CHECK(timer.clock(0, 100) == 0);
  timer.gate(0, true);
  CHECK(timer.clock(0, 12) == 4);
}

TEST_CASE("8253 reloads between a count's two writes with the new low byte", "[i8253]") {
  // Area 5150's last part writes 004B over 001F, and the counter runs out between the two bytes.
  I8253 timer;
  timer.write(3, 0x34); // pair, mode 2
  timer.write(0, 4);
  timer.write(0, 0);
  timer.gate(0, true);
  timer.clock(0, 2);
  timer.write(0, 9);
  CHECK(timer.clock(0, 2) == 1); // the 4 runs out and 9 is loaded
  timer.clock(0);
  timer.write(0, 0);
  CHECK(timer.clock(0, 7) == 0);
  CHECK(timer.clock(0) == 1);
}

TEST_CASE("8253 loads a count at the next edge but one when written with CLK high", "[i8253]") {
  for (const bool clock_high : {false, true}) {
    I8253 timer;
    timer.write(3, 0x14); // low byte, mode 2
    timer.write(0, 5, clock_high);
    timer.gate(0, true);
    int clocks = 1;
    while (timer.clock(0) == 0) {
      ++clocks;
    }
    CHECK(clocks == (clock_high ? 6 : 5));
  }
}

TEST_CASE("8253 mode 5 waits for a trigger and accepts a second trigger", "[i8253]") {
  I8253 timer;
  timer.write(3, 0x1a);
  timer.write(0, 4);
  CHECK(timer.clock(0, 12) == 0);
  timer.gate(0, true);
  CHECK(timer.clock(0, 4) == 0);
  timer.gate(0, false);
  timer.gate(0, true);
  CHECK(timer.clock(0, 4) == 0);
  CHECK(timer.clock(0) == 1);
  timer.clock(0);
  CHECK(timer.output(0));
}

TEST_CASE("8254 read-back gives a counter's status, then its count", "[i8253]") {
  I8253 timer(I8253::Part::k8254);
  timer.gate(0, true);
  timer.write(3, 0x36); // counter 0, pair, mode 3
  timer.write(0, 0x10);
  timer.write(0, 0x00);
  timer.write(3, 0xE2);         // status only
  CHECK(timer.read(0) == 0xF6); // OUT high, the count not loaded yet
  timer.clock(0);
  timer.write(3, 0xC2); // status and count
  timer.clock(0, 3);
  CHECK(timer.read(0) == 0xB6);
  CHECK(timer.read(0) == 0x10);
  CHECK(timer.read(0) == 0x00);
  CHECK(timer.read(0) == 0x0A); // and the counter itself again

  I8253 older;
  older.write(3, 0x36);
  older.write(3, 0xE2); // reserved: nothing latched
  CHECK(older.read(0) == 0x00);
}

TEST_CASE("8254 read-back latches several counters at once", "[i8253]") {
  I8253 timer(I8253::Part::k8254);
  for (int channel = 0; channel < 3; ++channel) {
    timer.gate(channel, true);
    timer.write(3, static_cast<std::uint8_t>((channel << 6) | 0x14)); // low byte, mode 2
    timer.write(channel, 100);
    timer.clock(channel, 1 + channel);
  }
  timer.write(3, 0xDE); // all three counts
  for (int channel = 0; channel < 3; ++channel) {
    timer.clock(channel, 10);
    CHECK(timer.read(channel) == 100 - channel);
    CHECK(timer.read(channel) == 90 - channel);
  }
}

TEST_CASE("8253 counts the same however many clocks it is given at once", "[i8253]") {
  for (int mode = 0; mode < 6; ++mode) {
    for (const int divisor : {1, 2, 3, 7, 10, 200}) {
      I8253 single;
      I8253 several;
      int single_falls = 0;
      int several_falls = 0;
      for (I8253* timer : {&single, &several}) {
        timer->write(3, static_cast<std::uint8_t>(0x30 | (mode << 1)));
        timer->write(0, static_cast<std::uint8_t>(divisor));
        timer->write(0, 0);
        timer->gate(0, true);
      }
      for (int step = 1; step < 60; ++step) {
        for (int i = 0; i < step; ++i) {
          const bool before = single.output(0);
          const int quiet = single.clocks_to_change(0);
          single_falls += single.clock(0);
          if (single.output(0) != before) {
            CHECK(quiet == 1);
          }
        }
        several_falls += several.clock(0, step);
        REQUIRE(single.output(0) == several.output(0));
        REQUIRE(single.read(0) == several.read(0));
        REQUIRE(single.read(0) == several.read(0));
      }
      CHECK(single_falls == several_falls);
    }
  }
}

TEST_CASE("KR580VI53 takes a count one clock later, and counts on from the old one without a trigger", "[i8253]") {
  I8253 timer(I8253::Part::kKr580Vi53);
  timer.gate(0, true);
  const auto count = [&] {
    timer.write(3, 0x00);
    const int low = timer.read(0);
    return low | (timer.read(0) << 8);
  };
  timer.write(3, 0x30);
  timer.write(0, 0xFF);
  timer.write(0, 0xFF);
  timer.clock(0, 8);
  CHECK(count() == 0xFFF9); // as Gorodetsky's I8253 test shows for mode 0
  timer.write(3, 0x32);
  timer.clock(0, 100);
  CHECK(count() == 0xFFF9); // stopped
  timer.write(0, 0x34);
  timer.write(0, 0x12);
  timer.clock(0, 12);
  CHECK(count() == 0xFFEF);
  CHECK(timer.output(0));
  timer.gate(0, false);
  timer.gate(0, true);
  timer.clock(0, 1);
  CHECK(count() == 0x1234);
  CHECK_FALSE(timer.output(0));
}

TEST_CASE("A counter's value can be read after its mode is set again", "[i8253]") {
  I8253 timer;
  timer.gate(2, false);
  timer.write(3, 0xB0);
  timer.write(2, 0xFF);
  timer.write(2, 0x5A);
  timer.clock(2, 3);
  timer.write(3, 0x80); // latch
  timer.write(3, 0xB0);
  timer.clock(2, 3);
  CHECK(timer.read(2) == 0xFF);
  CHECK(timer.read(2) == 0x5A);
}

TEST_CASE("I8253: the clocks skipped leave what counting them one by one does", "[i8253]") {
  for (int mode = 0; mode < 6; ++mode) {
    for (const int count : {1, 2, 3, 7, 18, 255, 1000, 0}) {
      CAPTURE(mode, count);
      I8253 counted;
      I8253 skipping;
      for (I8253* timer : {&counted, &skipping}) {
        timer->gate(0, true);
        timer->write(3, static_cast<std::uint8_t>(0x30 | mode << 1));
        timer->write(0, static_cast<std::uint8_t>(count));
        timer->write(0, static_cast<std::uint8_t>(count >> 8));
        timer->gate(0, false);
        timer->gate(0, mode != 0); // starts the modes that wait for it
      }
      bool same = true;
      int elapsed = 0;
      while (elapsed < 5000) {
        if (elapsed > 3000) {
          counted.gate(0, true);
          skipping.gate(0, true);
        }
        const int quiet = std::min(skipping.quiet_clocks(0), 700);
        const bool level = counted.output(0);
        for (int clock = 0; clock < quiet; ++clock) {
          counted.clock(0);
          same = same && counted.output(0) == level;
        }
        skipping.skip(0, quiet);
        counted.clock(0);
        skipping.clock(0);
        elapsed += quiet + 1;
        same = same && counted.output(0) == skipping.output(0);
        for (I8253* timer : {&counted, &skipping}) {
          timer->write(3, 0);
        }
        same = same && counted.read(0) == skipping.read(0) && counted.read(0) == skipping.read(0);
      }
      CHECK(same);
    }
  }
}

} // namespace
