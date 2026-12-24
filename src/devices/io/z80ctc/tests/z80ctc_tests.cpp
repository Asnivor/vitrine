// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Z80 CTC against Zilog's description of it: timer periods, counter mode, the trigger, the daisy chain.

#include "devices/io/z80ctc/z80ctc.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Z80Ctc;

namespace {

constexpr std::uint8_t kTimer16 = Z80Ctc::kInterrupt | Z80Ctc::kTimeConstant | Z80Ctc::kControl;  // &85
constexpr std::uint8_t kCounter = Z80Ctc::kInterrupt | Z80Ctc::kCounter | Z80Ctc::kTimeConstant | Z80Ctc::kControl;

} // namespace

TEST_CASE("Z80 CTC: a timer counts its constant times its prescaler", "[z80ctc]") {
  Z80Ctc ctc;
  ctc.write(0, 0x40, 0);  // the vector
  ctc.write(2, kTimer16, 100);
  ctc.write(2, 10, 100);
  // it starts two clocks after the constant, and steps every 16
  const std::int64_t start = 100 + Z80Ctc::kStartDelay;
  CHECK(ctc.next_event() == start + 160);
  CHECK(ctc.next_event(2) == start + 160);
  CHECK(ctc.next_event(1) == Z80Ctc::kNever);
  CHECK(ctc.read(2, start + 47) == 8);
  CHECK(ctc.read(2, start + 48) == 7);
  ctc.run_to(start + 159);
  CHECK_FALSE(ctc.interrupt_request());
  ctc.run_to(start + 160);
  CHECK(ctc.interrupt_request());
  CHECK(ctc.vector_peek() == 0x44);
  // it reloads and runs on: the next zero count 160 later
  CHECK(ctc.next_event() == start + 320);
  CHECK(ctc.read(2, start + 161) == 10);
}

TEST_CASE("Z80 CTC: prescaler 256 and a constant of 0 (256)", "[z80ctc]") {
  Z80Ctc ctc;
  ctc.write(1, kTimer16 | Z80Ctc::kPrescale256, 0);
  ctc.write(1, 0, 0);
  CHECK(ctc.next_event() == Z80Ctc::kStartDelay + 256 * 256);
  CHECK(ctc.read(1, Z80Ctc::kStartDelay + 255) == 0);  // (256 reads as 0)
  CHECK(ctc.read(1, Z80Ctc::kStartDelay + 256) == 255);
}

TEST_CASE("Z80 CTC: a constant written while counting comes in at the next zero count", "[z80ctc]") {
  Z80Ctc ctc;
  ctc.write(0, kTimer16, 0);
  ctc.write(0, 4, 0);
  const std::int64_t first = Z80Ctc::kStartDelay + 64;
  ctc.write(0, kTimer16, 10);  // (no reset: a new constant follows)
  ctc.write(0, 8, 10);
  CHECK(ctc.next_event() == first);
  ctc.run_to(first);
  CHECK(ctc.next_event() == first + 8 * 16);
}

TEST_CASE("Z80 CTC: counter mode counts its active edges", "[z80ctc]") {
  SECTION("falling") {
    Z80Ctc ctc;
    ctc.set_trigger(3, true, 0);
    ctc.write(3, kCounter, 0);
    ctc.write(3, 3, 0);
    for (int i = 0; i < 2; ++i) {
      ctc.set_trigger(3, false, 10 + i * 10);
      ctc.set_trigger(3, true, 15 + i * 10);
    }
    CHECK(ctc.read(3, 40) == 1);
    CHECK_FALSE(ctc.interrupt_request());
    ctc.set_trigger(3, false, 40);
    CHECK(ctc.interrupt_request());
    CHECK(ctc.read(3, 41) == 3);  // reloaded
  }
  SECTION("rising, by pulses") {
    Z80Ctc ctc;
    ctc.write(3, kCounter | Z80Ctc::kRisingEdge, 0);
    ctc.write(3, 2, 0);
    ctc.pulse_trigger(3, 5);
    CHECK(ctc.read(3, 6) == 1);
    ctc.pulse_trigger(3, 7);
    CHECK(ctc.interrupt_request());
  }
}

TEST_CASE("Z80 CTC: a timer waiting for its trigger starts on the edge", "[z80ctc]") {
  Z80Ctc ctc;
  ctc.set_trigger(1, false, 0);
  ctc.write(1, kTimer16 | Z80Ctc::kTriggerStart | Z80Ctc::kRisingEdge, 0);
  ctc.write(1, 2, 0);
  CHECK(ctc.next_event() == Z80Ctc::kNever);
  ctc.run_to(1000);
  CHECK_FALSE(ctc.interrupt_request());
  ctc.set_trigger(1, true, 1000);
  CHECK(ctc.next_event() == 1000 + Z80Ctc::kStartDelay + 32);
}

TEST_CASE("Z80 CTC: a clocked trigger counts on its grid", "[z80ctc]") {
  // the MTX's channel 1: counter mode on 4 MHz / 13, constant 64 (the tape's period: 832 cycles)
  Z80Ctc ctc;
  ctc.set_trigger_clock(1, 13, 0);
  ctc.write(1, kCounter, 5);
  ctc.write(1, 64, 5);
  CHECK(ctc.next_event() == 13 * 64);
  ctc.run_to(13 * 64);
  CHECK(ctc.interrupt_request());
  CHECK(ctc.next_event() == 2 * 13 * 64);
  CHECK(ctc.read(1, 13 * 64 + 13 * 10) == 54);
}

TEST_CASE("Z80 CTC: a counter whose clock is taken away counts edges, and goes on when it is back", "[z80ctc]") {
  // the LINK 480Z's channel 1: 125 kHz, or a tape's signal
  Z80Ctc ctc;
  ctc.set_trigger_clock(1, 32, 0);
  ctc.write(1, kCounter, 0);
  ctc.write(1, 10, 0);
  CHECK(ctc.read(1, 32 * 4) == 6);
  ctc.switch_trigger_clock(1, 0, 0, 32 * 4);
  CHECK(ctc.next_event() == Z80Ctc::kNever);
  CHECK(ctc.read(1, 32 * 100) == 6);
  for (int edge = 0; edge < 5; ++edge) {
    ctc.pulse_trigger(1, 32 * 100 + edge);
  }
  CHECK(ctc.read(1, 32 * 101) == 1);
  CHECK_FALSE(ctc.interrupt_request());
  ctc.switch_trigger_clock(1, 32, 0, 32 * 101);
  CHECK(ctc.next_event() == 32 * 102);
  ctc.run_to(32 * 102);
  CHECK(ctc.interrupt_request());
}

TEST_CASE("Z80 CTC: a software reset stops a channel; turning its interrupt off withdraws the request",
          "[z80ctc]") {
  Z80Ctc ctc;
  ctc.write(2, kTimer16, 0);
  ctc.write(2, 1, 0);
  ctc.run_to(100);
  CHECK(ctc.pending(2));
  ctc.write(2, Z80Ctc::kInterrupt | Z80Ctc::kReset | Z80Ctc::kControl, 100);
  CHECK_FALSE(ctc.running(2));
  CHECK(ctc.pending(2));  // a request already made stays
  CHECK(ctc.next_event() == Z80Ctc::kNever);
  ctc.write(2, Z80Ctc::kReset | Z80Ctc::kControl, 110);
  CHECK_FALSE(ctc.pending(2));
  CHECK_FALSE(ctc.interrupt_request());
}

TEST_CASE("Z80 CTC: the daisy chain: priority, service and RETI", "[z80ctc]") {
  Z80Ctc ctc;
  ctc.write(0, 0xF0, 0);
  for (int ch = 1; ch < 4; ++ch) {
    ctc.write(ch, kCounter, 0);
    ctc.write(ch, 1, 0);
  }
  ctc.pulse_trigger(3, 10);
  ctc.pulse_trigger(1, 11);
  REQUIRE(ctc.interrupt_request());
  CHECK(ctc.acknowledge() == 0xF2);  // channel 1 first
  CHECK(ctc.in_service(1));
  CHECK_FALSE(ctc.interrupt_request());  // channel 3 waits for channel 1's RETI
  CHECK_FALSE(ctc.ieo(true));
  // a higher channel can still interrupt the handler
  ctc.write(0, kCounter, 20);
  ctc.write(0, 1, 20);
  ctc.pulse_trigger(0, 21);
  CHECK(ctc.interrupt_request());
  CHECK(ctc.acknowledge() == 0xF0);
  ctc.reti();  // channel 0's
  CHECK(ctc.in_service(1));
  CHECK_FALSE(ctc.interrupt_request());
  ctc.reti();  // channel 1's
  CHECK(ctc.interrupt_request());
  CHECK(ctc.acknowledge() == 0xF6);
  ctc.reti();
  CHECK(ctc.ieo(true));
  CHECK_FALSE(ctc.ieo(false));
}

TEST_CASE("Z80 CTC: ZC/TO cascades one channel into another", "[z80ctc]") {
  struct Wire {
    Z80Ctc* ctc;
    std::vector<std::int64_t> pulses;
  } wire{nullptr, {}};
  Z80Ctc ctc;
  wire.ctc = &ctc;
  ctc.set_zero_count_listener(
      [](void* context, int channel, std::int64_t cycle) {
        auto* w = static_cast<Wire*>(context);
        w->pulses.push_back(cycle);
        if (channel == 0) {
          w->ctc->pulse_trigger(1, cycle);  // ZC/TO0 wired to CLK/TRG1
        }
      },
      &wire);
  ctc.write(0, Z80Ctc::kTimeConstant | Z80Ctc::kControl, 0);  // timer, no interrupt
  ctc.write(0, 1, 0);
  ctc.write(1, kCounter, 0);
  ctc.write(1, 3, 0);
  ctc.run_to(Z80Ctc::kStartDelay + 16 * 3);
  CHECK(wire.pulses.size() == 4);  // three from channel 0, then channel 1's
  CHECK(ctc.pending(1));
}

TEST_CASE("Z80 CTC: its state round-trips", "[z80ctc]") {
  Z80Ctc a;
  a.write(0, 0x80, 0);
  a.write(2, kTimer16, 0);
  a.write(2, 37, 0);
  a.run_to(1000);
  std::vector<std::byte> bytes;
  auto w = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(w);
  Z80Ctc b;
  auto r = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(r);
  CHECK(b.next_event() == a.next_event());
  CHECK(b.read(2, 1500) == a.read(2, 1500));
  CHECK(b.vector() == 0x80);
}
