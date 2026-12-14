// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6846/mc6846.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mc6846;

namespace {
Mc6846 start_timer(int mode) {
  Mc6846 timer;
  timer.write(Mc6846::kCounterHigh, 0);
  timer.write(Mc6846::kCounterLow, 1);
  timer.write(Mc6846::kTcr, static_cast<std::uint8_t>(mode | 0xc2));
  return timer;
}
} // namespace

TEST_CASE("MC6846 continuous timer toggles and needs CSR then counter to clear IRQ", "[mc6846]") {
  auto timer = start_timer(Mc6846::kContinuous);
  timer.tick();
  CHECK_FALSE(timer.irq());
  timer.tick();
  CHECK(timer.cto());
  timer.read(Mc6846::kCounterLow);
  CHECK(timer.read(Mc6846::kCsrMirror) == 0x81);
  timer.read(Mc6846::kCounterHigh);
  CHECK_FALSE(timer.irq());
  timer.tick();
  timer.tick();
  CHECK_FALSE(timer.cto());
}

TEST_CASE("MC6846 deferred reload waits for timeout", "[mc6846]") {
  auto timer = start_timer(Mc6846::kDeferred);
  timer.tick();
  timer.write(Mc6846::kCounterLow, 5);
  CHECK(timer.read(Mc6846::kCounterLow) == 0);
  timer.tick();
  CHECK(timer.read(Mc6846::kCounterLow) == 5);
  CHECK(timer.cto());
}

TEST_CASE("MC6846 cascaded output stays high across periods", "[mc6846]") {
  auto timer = start_timer(Mc6846::kCascaded);
  for (int cycle = 0; cycle < 4; ++cycle) {
    timer.tick();
    CHECK(timer.cto() == (cycle >= 1));
  }
}

TEST_CASE("MC6846 single shot rises after one divided clock", "[mc6846]") {
  auto timer = start_timer(Mc6846::kSingleShot);
  timer.write(Mc6846::kTcr, 0x76);
  for (int cycle = 1; cycle <= 32; ++cycle) {
    timer.tick();
    CHECK(timer.cto() == (cycle >= 8 && cycle < 16));
  }
  CHECK(timer.irq());
}

TEST_CASE("MC6846 direction and CP edge flags", "[mc6846]") {
  Mc6846 timer;
  timer.write(Mc6846::kPcr, 0x1b);
  timer.write(Mc6846::kDdr, 0xf0);
  timer.write(Mc6846::kPort, 0x55);
  timer.set_cp1(true);
  CHECK(timer.read(Mc6846::kCsr) == 0x82);
  timer.set_cp2(true);
  CHECK(timer.read(Mc6846::kPort, 0xaa) == 0x5a);
  CHECK(timer.read(Mc6846::kCsr) == 0x84);
  timer.write(Mc6846::kPort, 0);
  CHECK_FALSE(timer.irq());
  timer.write(Mc6846::kPcr, 0x38);
  CHECK(timer.cp2());
}
