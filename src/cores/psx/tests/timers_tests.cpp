// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/timers.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::cores::psx::Interrupts;
using vitrine::cores::psx::Timers;

TEST_CASE("PlayStation interrupt status latches edges while masked", "[psx]") {
  Interrupts irq;
  irq.line(Interrupts::kGpu, true);
  CHECK_FALSE(irq.pending());
  irq.set_mask(0xffff);
  CHECK(irq.mask() == 0x7ff);
  CHECK(irq.pending());
  irq.acknowledge(~2u);
  irq.line(Interrupts::kGpu, true);
  CHECK_FALSE(irq.pending());
  irq.line(Interrupts::kGpu, false);
  irq.line(Interrupts::kGpu, true);
  CHECK(irq.pending());
}

TEST_CASE("PlayStation timer comparison, held zero and alternating requests", "[psx]") {
  Timers timers;
  Interrupts irq;
  timers.write(0, Timers::kTarget, 1);
  timers.write(0, Timers::kMode, 0xd8); // ZRET, CMP, REPT, LEVL
  constexpr unsigned kCounts[] = {0, 1, 0, 0, 1, 0, 0, 1};
  for (unsigned i = 0; i < 8; ++i) {
    CAPTURE(i);
    timers.advance(1, 0, irq);
    CHECK(timers.read(0, Timers::kCount) == kCounts[i]);
    CHECK(irq.status() == (i == 1 || i == 7 ? 16u : 0u));
    irq.acknowledge(0);
  }
  CHECK(timers.read(0, Timers::kMode) == 0x8d8);
  CHECK(timers.read(0, Timers::kMode) == 0xd8);
}

TEST_CASE("PlayStation timer clocks and gates", "[psx]") {
  Timers timers;
  Interrupts irq;
  timers.write(0, Timers::kMode, 0x101); // Dot clock, paused in HBlank
  timers.write(1, Timers::kMode, 0x107); // HBlank edges after first VBlank
  timers.write(2, Timers::kMode, 0x200); // System clock divided by eight
  timers.advance(15, 4, irq);
  timers.hblank(true, irq);
  timers.advance(9, 2, irq);
  CHECK(timers.read(0, Timers::kCount) == 3);
  CHECK(timers.read(1, Timers::kCount) == 0);
  CHECK(timers.read(2, Timers::kCount) == 2);
  timers.vblank(true, irq);
  for (int i = 0; i < 4; ++i) {
    timers.hblank(false, irq);
    timers.hblank(true, irq);
  }
  CHECK(timers.read(1, Timers::kCount) == 3);
  CHECK(irq.status() == 1);
}

TEST_CASE("PlayStation timer above target wraps before comparison and fires only once", "[psx]") {
  Timers timers;
  Interrupts irq;
  timers.write(2, Timers::kTarget, 3);
  timers.write(2, Timers::kMode, 0x38);
  timers.write(2, Timers::kCount, 0xfffe);
  timers.advance(2, 0, irq);
  CHECK(irq.status() == 64);
  irq.acknowledge(0);
  timers.advance(4, 0, irq);
  CHECK(timers.read(2, Timers::kCount) == 3);
  CHECK(timers.read(2, Timers::kMode) == 0x1c38);
  CHECK(irq.status() == 0);
}

} // namespace
