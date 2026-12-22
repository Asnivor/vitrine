// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530mac/z8530mac.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 7833600;
constexpr std::uint32_t kPclk = 3672000;
constexpr int kA = Z8530Mac::kA;
constexpr int kB = Z8530Mac::kB;

struct Bench {
  Z8530Mac scc{kClock, kPclk, kPclk};
  std::uint64_t now = 0;

  void set(int channel, int reg, int value) {
    if (reg > 0) {
      scc.write_control(channel, static_cast<std::uint8_t>(reg > 7 ? 0x08 | (reg & 7) : reg), now);
    }
    scc.write_control(channel, static_cast<std::uint8_t>(value), now);
  }
  int get(int channel, int reg) {
    if (reg > 0) {
      scc.write_control(channel, static_cast<std::uint8_t>(reg > 7 ? 0x08 | (reg & 7) : reg), now);
    }
    return scc.read_control(channel, now);
  }
  // 9600 baud, eight bits, one stop bit, from the generator
  void set_up_serial(int channel) {
    set(channel, 4, 0x4c - 0x08);
    set(channel, 11, 0x50);
    set(channel, 12, 10);
    set(channel, 13, 0);
    set(channel, 14, 0x03);
    set(channel, 3, 0xc1);
    set(channel, 5, 0x6a);
  }
};

} // namespace

TEST_CASE("Z8530: a mouse's edge on DCD interrupts, and is held until it is reset", "[z8530mac]") {
  Bench bench;
  bench.set(kB, 2, 0x00);
  bench.set(kA, 9, 0x0a);
  bench.set(kA, 15, 0x08);
  bench.set(kA, 1, 0x01);
  bench.set(kB, 15, 0x08);
  bench.set(kB, 1, 0x01);
  bench.set(kA, 0, 0x10);
  CHECK_FALSE(bench.scc.interrupt());

  bench.scc.set_dcd(kA, true, bench.now);
  CHECK(bench.scc.interrupt());
  CHECK((bench.get(kA, 0) & 0x08) != 0);
  CHECK((bench.get(kB, 2) & 0x0e) == 0x0a);  // channel A, external
  CHECK(bench.get(kA, 3) == 0x08);
  // another edge while it waits: RR0 still shows the first
  bench.scc.set_dcd(kA, false, bench.now);
  CHECK((bench.get(kA, 0) & 0x08) != 0);
  bench.set(kA, 0, 0x10);
  CHECK(bench.scc.interrupt());  // the second edge has its turn
  CHECK((bench.get(kA, 0) & 0x08) == 0);
  bench.set(kA, 0, 0x10);
  CHECK_FALSE(bench.scc.interrupt());

  bench.scc.set_dcd(kB, true, bench.now);
  CHECK((bench.get(kB, 2) & 0x0e) == 0x02);
}

TEST_CASE("Z8530: a byte goes out in its bits' time, and round the local loop", "[z8530mac]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 14, 0x13);
  CHECK((bench.get(kA, 0) & 0x04) != 0);
  bench.scc.write_data(kA, 0x5a, bench.now);
  bench.scc.write_data(kA, 0xa5, bench.now);
  CHECK((bench.get(kA, 0) & 0x04) == 0);
  // ten bits of 16 clocks of twice 12 periods of PCLK
  constexpr std::uint64_t kByte = 10ull * 16 * 2 * 12 * kClock / kPclk;
  bench.now += kByte - 200;
  CHECK((bench.get(kA, 0) & 0x01) == 0);
  bench.now += 400;
  CHECK((bench.get(kA, 0) & 0x05) == 0x05);
  CHECK(bench.scc.read_data(kA, bench.now) == 0x5a);
  bench.now += kByte;
  CHECK(bench.scc.read_data(kA, bench.now) == 0xa5);
  CHECK((bench.get(kA, 1) & 0x01) != 0);  // all sent
  CHECK(bench.scc.sent(kA) == 2);
}

TEST_CASE("Z8530: the transmit and receive interrupts and their vectors", "[z8530mac]") {
  Bench bench;
  bench.set_up_serial(kB);
  bench.set(kA, 9, 0x0a);
  bench.set(kB, 1, 0x12);
  CHECK_FALSE(bench.scc.interrupt());
  bench.scc.write_data(kB, 1, bench.now);
  CHECK(bench.scc.interrupt());  // the buffer has emptied into the shifter
  CHECK((bench.get(kB, 2) & 0x0e) == 0x00);
  bench.set(kB, 0, 0x28);
  CHECK_FALSE(bench.scc.interrupt());
  bench.scc.receive(kB, 0x42, bench.now);
  CHECK(bench.scc.interrupt());
  CHECK((bench.get(kB, 2) & 0x0e) == 0x04);
  CHECK(bench.scc.read_data(kB, bench.now) == 0x42);
  CHECK_FALSE(bench.scc.interrupt());
}

TEST_CASE("Z8530: a receiver left full says that it overran", "[z8530mac]") {
  Bench bench;
  bench.set_up_serial(kA);
  for (int i = 0; i < 4; ++i) {
    bench.scc.receive(kA, static_cast<std::uint8_t>(i), bench.now);
  }
  CHECK((bench.get(kA, 1) & 0x20) != 0);
  bench.set(kA, 0, 0x30);
  CHECK((bench.get(kA, 1) & 0x20) == 0);
}

TEST_CASE("Z8530: the request line asks for a byte received", "[z8530mac]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 1, 0xe0);
  CHECK_FALSE(bench.scc.request());
  bench.scc.receive(kA, 1, bench.now);
  CHECK(bench.scc.request());
  bench.scc.read_data(kA, bench.now);
  CHECK_FALSE(bench.scc.request());
}

TEST_CASE("Z8530: a hardware reset turns the interrupts off", "[z8530mac]") {
  Bench bench;
  bench.set(kA, 9, 0x0a);
  bench.set(kA, 15, 0x08);
  bench.set(kA, 1, 0x01);
  bench.scc.set_dcd(kA, true, bench.now);
  CHECK(bench.scc.interrupt());
  bench.set(kA, 9, 0xc0);
  CHECK_FALSE(bench.scc.interrupt());
  CHECK(bench.get(kA, 3) == 0);
}

} // namespace vitrine::devices
