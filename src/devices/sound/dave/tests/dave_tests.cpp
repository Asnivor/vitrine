// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/dave/dave.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Dave;
using vitrine::devices::StereoSynth;

namespace {
void run(Dave& d, int cycles) {
  std::uint32_t now = 0;
  while (cycles > 0) {
    const int step = cycles < 1000 ? cycles : 1000;
    now += static_cast<std::uint32_t>(step);
    d.tick(step, now);
    cycles -= step;
  }
}
} // namespace

TEST_CASE("Dave: the four segments map 16 KB pages of the 4 MB space, and read back", "[dave]") {
  Dave d;
  d.configure(128 * 1024);  // pages F8-FF
  d.write_port(0xB3, 0xFC);
  d.write(0xC000, 0x5A);
  CHECK(d.read_physical(0xFC * 0x4000u) == 0x5A);
  CHECK(d.read_port(0xB3) == 0xFC);
  d.write_port(0xB1, 0x10);  // no RAM there
  d.write(0x4000, 0x11);
  CHECK(d.read(0x4000) == 0xFF);
  CHECK(d.wait_states(0xC000) > 0);  // a video page
}

TEST_CASE("Dave: the keyboard row is B5's low four bits", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.set_key(3, 5, true);
  d.write_port(0xB5, 0x43);  // row 3, and a tape remote bit that must not change the row
  CHECK(d.read_port(0xB5) == static_cast<std::uint8_t>(~0x20));
  d.write_port(0xB5, 0x02);
  CHECK(d.read_port(0xB5) == 0xFF);
  d.write_port(0xB5, 0x0C);  // no row 12
  CHECK(d.read_port(0xB5) == 0xFF);
}

TEST_CASE("Dave: interrupts latch on rising edges, raise /INT only when enabled, and clear when acknowledged",
          "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA7, 0x20);  // the selectable source: 50 Hz
  run(d, 80'000);            // a rising edge each 20 ms
  CHECK((d.interrupt_status() & Dave::kSelLatch) != 0);
  CHECK_FALSE(d.irq());  // not enabled
  d.write_port(0xB4, 0x01);  // enable it
  CHECK(d.irq());
  d.write_port(0xB4, 0x03);  // acknowledge (and keep it enabled)
  CHECK((d.interrupt_status() & Dave::kSelLatch) == 0);
  CHECK_FALSE(d.irq());
  // 1 Hz: its level flips each half second, latching as it rises
  d.write_port(0xB4, 0x04 | 0x02);
  run(d, 2'000'000);
  CHECK((d.interrupt_status() & Dave::k1HzLatch) != 0);
  CHECK(d.irq());
  // INT1 (Nick's VINT) latches on its rising edge only
  d.write_port(0xB4, 0x10 | 0x0A);
  d.set_int1(true);
  CHECK((d.interrupt_status() & Dave::kInt1Latch) != 0);
  d.write_port(0xB4, 0x10 | 0x20);  // acknowledge while VINT is still high
  d.set_int1(true);
  CHECK((d.interrupt_status() & Dave::kInt1Latch) == 0);  // no new edge
  CHECK((d.interrupt_status() & Dave::kInt1Level) != 0);
}

TEST_CASE("Dave: the 1 kHz source and a tone channel's edges clock the selectable interrupt", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  d.write_port(0xA7, 0x00);  // 1 kHz
  int latches = 0;
  d.write_port(0xB4, 0x01);
  for (int ms = 0; ms < 10; ++ms) {
    run(d, 4000);
    if (d.irq()) {
      ++latches;
      d.write_port(0xB4, 0x03);
    }
  }
  CHECK(latches == 10);
  // tone 0 at 250 kHz / 125: an edge every 500 us, a rising one every ms
  d.write_port(0xA0, 124);
  d.write_port(0xA1, 0);
  d.write_port(0xA7, 0x40);  // tone 0
  latches = 0;
  for (int ms = 0; ms < 10; ++ms) {
    run(d, 4000);
    if (d.irq()) {
      ++latches;
      d.write_port(0xB4, 0x03);
    }
  }
  CHECK(latches >= 9);
  CHECK(latches <= 11);
}

TEST_CASE("Dave: a tone reaches the stereo synth", "[dave]") {
  Dave d;
  d.configure(64 * 1024);
  StereoSynth synth;
  synth.set_rates(Dave::kCpuHz, 48000);
  d.attach(&synth);
  d.write_port(0xA0, 100);
  d.write_port(0xA8, 40);  // tone 0, left
  run(d, 79'872);
  const auto heard = synth.end_frame(79'872);
  bool any = false;
  for (std::size_t i = 0; i < heard.size(); i += 2) {
    any = any || heard[i] != 0;
  }
  CHECK(any);
}
