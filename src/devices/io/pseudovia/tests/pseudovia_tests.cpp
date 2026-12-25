// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/pseudovia/pseudovia.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::PseudoVia;

TEST_CASE("The pseudo-VIA interrupts for the picture's end when both enables are set", "[pseudovia]") {
  PseudoVia via(PseudoVia::Model::kV8);
  via.set_slot(PseudoVia::kVideoLine, true);
  CHECK((via.read(PseudoVia::kSlots) & 0x40) == 0);
  CHECK(!via.irq());
  via.write(PseudoVia::kSlotEnable, 0xc0);
  CHECK(!via.irq());
  via.write(PseudoVia::kEnable, 0x82);
  CHECK(via.irq());
  CHECK(via.read(PseudoVia::kFlags) == 0x82);
  via.write(PseudoVia::kFlags, 0x02); // the line still asks
  CHECK(via.irq());
  via.write(PseudoVia::kSlots, 0x40);
  CHECK(!via.irq());
}

TEST_CASE("The V8's sound interrupt is a level, and the RBV's an edge", "[pseudovia]") {
  PseudoVia v8(PseudoVia::Model::kV8);
  v8.write(PseudoVia::kEnable, 0x90);
  v8.set_sound(true);
  v8.write(PseudoVia::kFlags, 0x10);
  CHECK(v8.irq());
  v8.set_sound(false);
  CHECK(!v8.irq());

  PseudoVia rbv(PseudoVia::Model::kRbv);
  rbv.write(PseudoVia::kEnable, 0x90);
  rbv.set_sound(true);
  rbv.set_sound(false);
  CHECK(rbv.irq());
  rbv.write(PseudoVia::kFlags, 0x10);
  CHECK(!rbv.irq());
  rbv.write(PseudoVia::kEnable, 0xff);
  CHECK(rbv.read(PseudoVia::kEnable) == 0x1f);
}

TEST_CASE("The pseudo-VIA's video register reads the monitor's sense lines", "[pseudovia]") {
  PseudoVia via(PseudoVia::Model::kV8);
  via.set_monitor(6);
  via.write(PseudoVia::kVideo, 0x03);
  CHECK(via.read(PseudoVia::kVideo) == 0x33);
  CHECK(via.video() == 0x03);
}
