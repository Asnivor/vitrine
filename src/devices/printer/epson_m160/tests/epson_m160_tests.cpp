// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/printer/epson_m160/epson_m160.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::EpsonM160;

namespace {

constexpr int kClockHz = 1'000'000; // a cycle is a microsecond
constexpr int kStep = 600;
constexpr int kLine = 252 * kStep;

} // namespace

TEST_CASE("Epson M-160: a line of dots from its four heads, then the paper moves", "[epson_m160]") {
  EpsonM160 printer(kClockHz);
  printer.set_motor(true);
  // Step 4 is the second dot of the first head, step 5 that of the second.
  printer.advance(4 * kStep);
  printer.set_heads(0x01);
  printer.set_heads(0x00);
  printer.advance(kStep);
  printer.set_heads(0x02);
  printer.set_heads(0x00);
  CHECK(printer.rows().empty());
  printer.advance(kLine);
  REQUIRE(printer.rows().size() == EpsonM160::kRowBytes);
  std::vector<std::uint8_t> expected(EpsonM160::kRowBytes, 0);
  expected[0] = 0x40; // dot 1
  expected[4] = 0x04; // dot 37
  CHECK(std::vector<std::uint8_t>(printer.rows().begin(), printer.rows().end()) == expected);
}

TEST_CASE("Epson M-160: its two detectors", "[epson_m160]") {
  EpsonM160 printer(kClockHz);
  printer.set_motor(true);
  int changes = 0;
  int pulses = 0;
  int width = 0;
  bool timing = printer.timing();
  bool line_end = false;
  for (int time = 0; time < 2 * kLine; ++time) {
    printer.advance(1);
    changes += printer.timing() != timing ? 1 : 0;
    pulses += printer.line_end() && !line_end ? 1 : 0;
    width += printer.line_end() ? 1 : 0;
    timing = printer.timing();
    line_end = printer.line_end();
  }
  CHECK(changes == 2 * 252);
  CHECK(pulses == 2);
  CHECK(width == 2 * 300);
}

TEST_CASE("Epson M-160: the brake stops it, and nothing prints while it stands", "[epson_m160]") {
  EpsonM160 printer(kClockHz);
  printer.set_motor(true);
  printer.set_brake(true);
  printer.set_heads(0x0F);
  printer.advance(2 * kLine);
  CHECK(printer.rows().empty());
  printer.set_brake(false);
  printer.advance(kLine);
  REQUIRE(printer.rows().size() == EpsonM160::kRowBytes);
  for (const std::uint8_t byte : printer.rows()) {
    CHECK(byte == 0);
  }
}
