// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mk3870_timer/mk3870_timer.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Mk3870Timer;

TEST_CASE("MK3870 timer: it asks for an interrupt each time it has counted what was written", "[mk3870]") {
  Mk3870Timer timer;
  timer.write_timer(100, 0);
  timer.write_control(0xAA, 1'000); // by 40, counting, with its interrupt
  timer.run_to(4'999);
  CHECK_FALSE(timer.interrupt());
  CHECK(timer.read_timer(4'999) == 1);
  timer.run_to(5'000);
  CHECK(timer.interrupt());
  CHECK(timer.read_timer(5'000) == 100);
  CHECK(timer.acknowledge() == 0x0020);
  CHECK_FALSE(timer.interrupt());
  timer.run_to(8'999);
  CHECK_FALSE(timer.interrupt());
  timer.run_to(9'000);
  CHECK(timer.interrupt());
}

TEST_CASE("MK3870 timer: 0 is 256, and a stopped one keeps its count", "[mk3870]") {
  Mk3870Timer timer;
  timer.write_timer(0, 0);
  timer.write_control(0x2A, 0); // by 2
  CHECK(timer.read_timer(2) == 255);
  timer.write_control(0x22, 3);
  CHECK(timer.read_timer(1'000) == 255);
  timer.write_control(0x2A, 1'000);
  timer.run_to(1'000 + 2 * 255 - 1);
  CHECK_FALSE(timer.interrupt());
  timer.run_to(1'000 + 2 * 255);
  CHECK(timer.interrupt());
}

TEST_CASE("MK3870 timer: a request waits for its interrupt to be enabled", "[mk3870]") {
  Mk3870Timer timer;
  timer.write_timer(1, 0);
  timer.write_control(0x28, 0);
  timer.run_to(2);
  CHECK_FALSE(timer.interrupt());
  timer.write_control(0x02, 3);
  CHECK(timer.interrupt());
  timer.write_timer(5, 4); // which takes it back
  CHECK_FALSE(timer.interrupt());
}
