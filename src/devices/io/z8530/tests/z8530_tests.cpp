// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530/z8530.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 7833600;
constexpr std::uint32_t kPclk = 3672000;
constexpr int kA = Z8530::kChannelA;
constexpr int kB = Z8530::kChannelB;

struct Bench {
  Z8530 scc{{kClock, 1, kPclk, kPclk}};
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

TEST_CASE("Z8530: a mouse's edge on DCD interrupts, and is held until it is reset", "[z8530]") {
  Bench bench;
  bench.set(kB, 2, 0x00);
  bench.set(kA, 9, 0x0a);
  bench.set(kA, 15, 0x08);
  bench.set(kA, 1, 0x01);
  bench.set(kB, 15, 0x08);
  bench.set(kB, 1, 0x01);
  bench.set(kA, 0, 0x10);
  CHECK_FALSE(bench.scc.irq());

  bench.scc.set_dcd(kA, true, bench.now);
  CHECK(bench.scc.irq());
  CHECK((bench.get(kA, 0) & 0x08) != 0);
  CHECK((bench.get(kB, 2) & 0x0e) == 0x0a); // channel A, external
  CHECK(bench.get(kA, 3) == 0x08);
  // another edge while it waits: RR0 still shows the first
  bench.scc.set_dcd(kA, false, bench.now);
  CHECK((bench.get(kA, 0) & 0x08) != 0);
  bench.set(kA, 0, 0x10);
  CHECK(bench.scc.irq()); // the second edge has its turn
  CHECK((bench.get(kA, 0) & 0x08) == 0);
  bench.set(kA, 0, 0x10);
  CHECK_FALSE(bench.scc.irq());

  bench.scc.set_dcd(kB, true, bench.now);
  CHECK((bench.get(kB, 2) & 0x0e) == 0x02);
}

TEST_CASE("Z8530: a byte goes out in its bits' time, and round the local loop", "[z8530]") {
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
  CHECK((bench.get(kA, 1) & 0x01) != 0); // all sent
  CHECK(bench.scc.sent(kA) == 2);
}

TEST_CASE("Z8530: the transmit and receive interrupts and their vectors", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kB);
  bench.set(kA, 9, 0x0a);
  bench.set(kB, 1, 0x12);
  CHECK_FALSE(bench.scc.irq());
  bench.scc.write_data(kB, 1, bench.now);
  CHECK(bench.scc.irq()); // the buffer has emptied into the shifter
  CHECK((bench.get(kB, 2) & 0x0e) == 0x00);
  bench.set(kB, 0, 0x28);
  CHECK_FALSE(bench.scc.irq());
  bench.scc.receive(kB, 0x42, bench.now);
  CHECK(bench.scc.irq());
  CHECK((bench.get(kB, 2) & 0x0e) == 0x04);
  CHECK(bench.scc.read_data(kB, bench.now) == 0x42);
  CHECK_FALSE(bench.scc.irq());
}

TEST_CASE("Z8530: an overrun shows with the byte that was written over", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 9, 0x09);
  bench.set(kA, 1, 0x18); // an interrupt for the special conditions only
  for (int i = 1; i <= 4; ++i) {
    bench.scc.receive(kA, static_cast<std::uint8_t>(i), bench.now);
  }
  CHECK((bench.get(kA, 1) & 0x20) == 0);
  CHECK_FALSE(bench.scc.irq());
  CHECK(bench.scc.read_data(kA, bench.now) == 1);
  CHECK(bench.scc.read_data(kA, bench.now) == 2);
  CHECK((bench.get(kA, 1) & 0x20) != 0);
  CHECK(bench.scc.irq());
  CHECK((bench.get(kB, 2) & 0x0e) == 0x0e); // channel A, special receive condition
  CHECK(bench.scc.read_data(kA, bench.now) == 4);
  CHECK((bench.get(kA, 1) & 0x20) != 0);
  bench.set(kA, 0, 0x30);
  CHECK((bench.get(kA, 1) & 0x20) == 0);
  CHECK_FALSE(bench.scc.irq());
}

TEST_CASE("Z8530: the request line asks for a byte received", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 1, 0xe0);
  CHECK_FALSE(bench.scc.request());
  bench.scc.receive(kA, 1, bench.now);
  CHECK(bench.scc.request());
  bench.scc.read_data(kA, bench.now);
  CHECK_FALSE(bench.scc.request());
}

TEST_CASE("Z8530: a hardware reset turns the interrupts off", "[z8530]") {
  Bench bench;
  bench.set(kA, 9, 0x0a);
  bench.set(kA, 15, 0x08);
  bench.set(kA, 1, 0x01);
  bench.scc.set_dcd(kA, true, bench.now);
  CHECK(bench.scc.irq());
  bench.set(kA, 9, 0xc0);
  CHECK_FALSE(bench.scc.irq());
  CHECK(bench.get(kA, 3) == 0);
}

TEST_CASE("Z8530: the acknowledge cycle holds off what is below until the service ends", "[z8530]") {
  Bench bench;
  bench.set(kB, 2, 0x50);
  bench.set(kA, 9, 0x09);
  bench.set(kB, 14, 0x00); // the reset leaves it in loopback, deaf to its line
  bench.set(kB, 1, 0x10);
  bench.scc.receive(kB, 0x11, bench.now); // the receiver is off
  CHECK_FALSE(bench.scc.irq());
  CHECK(bench.scc.acknowledge() == -1);
  bench.set(kB, 3, 0xc1);
  bench.scc.receive(kB, 0x12, bench.now);
  bench.scc.receive(kB, 0x34, bench.now);
  REQUIRE(bench.scc.irq());
  CHECK(bench.get(kA, 3) == 0x04);
  CHECK(bench.scc.acknowledge() == 0x54);
  CHECK_FALSE(bench.scc.irq());
  CHECK(bench.scc.read_data(kB, bench.now) == 0x12);
  CHECK_FALSE(bench.scc.irq());
  // Channel A's interrupts are above it.
  bench.set(kA, 1, 0x01);
  bench.set(kA, 15, 0x08);
  bench.scc.set_dcd(kA, true, bench.now);
  CHECK(bench.scc.irq());
  CHECK(bench.scc.acknowledge() == 0x5a);
  bench.set(kA, 0, 0x10);
  bench.set(kA, 0, 0x38);
  CHECK_FALSE(bench.scc.irq());
  bench.set(kB, 0, 0x38);
  CHECK(bench.scc.irq()); // the second byte is still waiting
  CHECK(bench.scc.read_data(kB, bench.now) == 0x34);
  CHECK_FALSE(bench.scc.irq());
}

TEST_CASE("Z8530: a transmitter waits for its clock and its enable", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 14, 0x02); // the generator stops
  bench.scc.write_data(kA, 0x33, bench.now);
  CHECK(bench.scc.next_event() == Z8530::kNever);
  CHECK((bench.get(kA, 0) & 0x04) == 0);
  bench.set(kA, 5, 0x62);
  bench.set(kA, 14, 0x03);
  CHECK(bench.scc.next_event() == Z8530::kNever);
  bench.set(kA, 5, 0x6a);
  CHECK(bench.scc.next_event() != Z8530::kNever);
  CHECK((bench.get(kA, 0) & 0x04) != 0);
  bench.scc.advance(bench.scc.next_event());
  CHECK(bench.scc.last_sent(kA) == 0x33);
}

TEST_CASE("Z8530: a clock that isn't a whole number of hertz, and the crystal on RTxC", "[z8530]") {
  Z8530 scc({157'500'000, 11, 3'579'545, 3'686'400});
  const auto set = [&](int reg, int value) {
    scc.write_control(kA, static_cast<std::uint8_t>(reg > 7 ? 0x08 | (reg & 7) : reg), 1000);
    scc.write_control(kA, static_cast<std::uint8_t>(value), 1000);
  };
  set(4, 0x44);
  set(5, 0x68);
  set(11, 0x50);
  set(12, 10);
  set(13, 0);
  set(14, 0x01);
  scc.write_data(kA, 0x41, 1000);
  CHECK(scc.next_event() == 1000 + 157'500'000ull * 10 / (11 * 9600));
}

TEST_CASE("Z8530: seven-bit characters lose their top bit, both ways", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set(kA, 3, 0x41);
  bench.set(kA, 5, 0x2a);
  bench.scc.receive(kA, 0xc1, bench.now);
  CHECK(bench.scc.read_data(kA, bench.now) == 0x41);
  bench.scc.write_data(kA, 0xc2, bench.now);
  bench.scc.advance(bench.scc.next_event());
  CHECK(bench.scc.last_sent(kA) == 0x42);
}

TEST_CASE("Z8530: a saved state continues identically", "[z8530]") {
  Bench bench;
  bench.set_up_serial(kA);
  bench.set_up_serial(kB);
  bench.set(kA, 9, 0x09);
  bench.set(kB, 1, 0x10);
  bench.scc.receive(kB, 0x77, bench.now);
  CHECK(bench.scc.acknowledge() >= 0);
  bench.scc.write_data(kA, 0x11, bench.now);
  bench.scc.write_data(kA, 0x22, bench.now);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  bench.scc.sync_state(writer);
  Bench copy;
  auto reader = emu::StateArchive::reader(state);
  copy.scc.sync_state(reader);
  CHECK(copy.scc.next_event() == bench.scc.next_event());
  CHECK_FALSE(copy.scc.irq());
  copy.set(kB, 0, 0x38);
  CHECK(copy.scc.irq());
  CHECK(copy.scc.read_data(kB, 0) == 0x77);
  copy.scc.advance(1'000'000);
  CHECK(copy.scc.sent(kA) == 2);
  CHECK(copy.scc.last_sent(kA) == 0x22);
}

} // namespace vitrine::devices
