// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc68901/mc68901.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

namespace vitrine::devices {
TEST_CASE("MC68901 timer reload and software EOI", "[mc68901]") {
  Mc68901 chip;
  chip.write(Mc68901::kVr, 0x48);
  chip.write(Mc68901::kIerb, 0x21);
  chip.write(Mc68901::kImrb, 0x21);
  chip.write(Mc68901::kTcdr, 192);
  chip.write(Mc68901::kTcdcr, 0x50);
  chip.clock(12287);
  CHECK_FALSE(chip.irq());
  chip.clock(1);
  CHECK(chip.acknowledge() == 0x45);
  chip.set_inputs(0xfe);
  CHECK_FALSE(chip.irq());
  chip.write(Mc68901::kIsrb, 0xdf);
  CHECK(chip.acknowledge() == 0x40);
}

TEST_CASE("MC68901 event edges and gated prescaler", "[mc68901]") {
  Mc68901 chip;
  chip.write(Mc68901::kTbdr, 2);
  chip.write(Mc68901::kTbcr, 8);
  chip.set_timer_input(1, true);
  chip.clock(800);
  CHECK(chip.read(Mc68901::kTbdr) == 2);
  chip.set_timer_input(1, false);
  CHECK(chip.read(Mc68901::kTbdr) == 1);
  chip.write(Mc68901::kTbcr, 9);
  chip.clock(3);
  chip.set_timer_input(1, true);
  chip.clock(4);
  CHECK(chip.read(Mc68901::kTbdr) == 1);
  chip.set_timer_input(1, false);
  chip.clock(1);
  CHECK(chip.read(Mc68901::kTbdr) == 2);
}
TEST_CASE("MC68901 Timer D drives serial loopback", "[mc68901]") {
  Mc68901 chip;
  chip.use_timer_d_for_serial(true);
  chip.write(Mc68901::kIera, 0x1e);
  chip.write(Mc68901::kImra, 0x1e);
  chip.write(Mc68901::kUcr, 0x8e); // x16, 8E1
  chip.write(Mc68901::kRsr, 1);
  chip.write(Mc68901::kTsr, 7);
  chip.write(Mc68901::kUdr, 0xa7);
  chip.write(Mc68901::kTddr, 1);
  chip.write(Mc68901::kTcdcr, 1);
  chip.clock(4);
  CHECK_FALSE(chip.serial_output());
  CHECK(chip.acknowledge() == 10);
  chip.write(Mc68901::kUdr, 0x52);
  constexpr int kBitTicks = 16 * 2 * 4;
  chip.clock(10 * kBitTicks);
  CHECK_FALSE(chip.irq());
  chip.clock(kBitTicks);
  CHECK(chip.acknowledge() == 12);
  CHECK(chip.read(Mc68901::kUdr) == 0xa7);
  CHECK(chip.acknowledge() == 10);
  chip.clock(11 * kBitTicks);
  CHECK(chip.acknowledge() == 12);
  CHECK(chip.read(Mc68901::kUdr) == 0x52);
  CHECK(chip.acknowledge() == 9);
}

TEST_CASE("MC68901 reports parity, framing and overrun errors", "[mc68901]") {
  Mc68901 chip;
  chip.write(Mc68901::kIera, 8);
  chip.write(Mc68901::kImra, 8);
  chip.write(Mc68901::kUcr, 0x2e); // x1, 7E1
  chip.write(Mc68901::kRsr, 1);
  chip.serial_clock(false);
  for (int bit = 0; bit < 7; ++bit) {
    chip.serial_clock(true);
  }
  chip.serial_clock(false);
  chip.serial_clock(false);
  CHECK(chip.acknowledge() == 11);
  CHECK(chip.read(Mc68901::kRsr) == 0xb1);
  chip.receive(0);
  CHECK(chip.acknowledge() == 11);
  CHECK(chip.read(Mc68901::kRsr) == 0xf1);
  CHECK(chip.read(Mc68901::kUdr) == 0x7f);
  CHECK(chip.read(Mc68901::kRsr) == 1);
}

TEST_CASE("MC68901 Timer B can clock the serial port", "[mc68901]") {
  Mc68901 chip;
  chip.use_timer_b_for_serial(true);
  chip.write(Mc68901::kUcr, 0x88);
  chip.write(Mc68901::kTsr, 1);
  chip.write(Mc68901::kTbdr, 13);
  chip.write(Mc68901::kTbcr, 1);
  chip.write(Mc68901::kUdr, 0x47);
  CHECK(chip.take_transmitted() == -1);
  chip.clock(2 * 13 * 4);
  CHECK(chip.take_transmitted() == 0x47);
  CHECK(chip.take_transmitted() == -1);
  CHECK_FALSE(chip.receiver_ready());
  chip.write(Mc68901::kRsr, 1);
  CHECK(chip.receiver_ready());
  chip.receive(0x1E);
  CHECK_FALSE(chip.receiver_ready());
  CHECK(chip.read(Mc68901::kUdr) == 0x1E);
}

TEST_CASE("MC68901 reset exposes idle pins and empty serial registers", "[mc68901]") {
  Mc68901 chip;

  // GPIP is not driven by the AER direction registers; all eight lines float high.
  CHECK(chip.read(Mc68901::kGpip) == 0xff);
  CHECK(chip.read(Mc68901::kAer) == 0);
  CHECK(chip.read(Mc68901::kDdr) == 0);
  CHECK(chip.read(Mc68901::kIera) == 0);
  CHECK(chip.read(Mc68901::kImra) == 0);
  CHECK(chip.read(Mc68901::kIpra) == 0);
  CHECK(chip.read(Mc68901::kTsr) == 0x80); // the transmit shift register is empty
  CHECK(chip.read(Mc68901::kRsr) == 0);
  CHECK(chip.read(Mc68901::kUdr) == 0);
  CHECK(chip.read(Mc68901::kTacr) == 0);
  CHECK(chip.read(Mc68901::kTadr) == 0); // zero in a timer data register means 256
  CHECK_FALSE(chip.irq());
}

TEST_CASE("MC68901 Timer C wraps at zero and raises its channel", "[mc68901]") {
  Mc68901 chip;
  chip.write(Mc68901::kIerb, 0x20);
  chip.write(Mc68901::kImrb, 0x20);
  chip.write(Mc68901::kVr, 0x40);
  chip.write(Mc68901::kTcdr, 1);
  chip.write(Mc68901::kTcdcr, 0x11);

  chip.clock(3);
  CHECK(chip.read(Mc68901::kTcdr) == 1);
  CHECK_FALSE(chip.irq());
  chip.clock(1);
  // A prescaler divide of 4 and a data value of 1 count 4 input clocks: zero reloads to 1.
  CHECK(chip.read(Mc68901::kTcdr) == 1);
  CHECK(chip.acknowledge() == 0x45); // Timer C is interrupt channel 5
  CHECK_FALSE(chip.irq());
}
} // namespace vitrine::devices
