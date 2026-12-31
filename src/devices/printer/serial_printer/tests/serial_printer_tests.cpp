// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The serial printer's receiver: bytes sent at its rate (and a little off it) arrive; a framing error is dropped.

#include "devices/printer/serial_printer/serial_printer.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

using vitrine::devices::SerialPrinter;

// Sends `text` as 8N2 frames with `bit` clock ticks a bit, from `t`; returns the time after.
std::int64_t send(SerialPrinter& p, std::int64_t t, const std::string& text, double bit, bool stop = true) {
  for (const unsigned char c : text) {
    const auto at = [&](int n) { return t + static_cast<std::int64_t>(n * bit); };
    p.line(at(0), false);  // start
    for (int b = 0; b < 8; ++b) {
      p.line(at(1 + b), (c >> b & 1) != 0);
    }
    p.line(at(9), stop);
    p.line(at(10), true);
    t = at(11);
  }
  p.line(t, true);
  return t;
}

std::string text(const SerialPrinter& p) { return {p.printed().begin(), p.printed().end()}; }

} // namespace

TEST_CASE("SerialPrinter: receives 8N1 at its rate, and within a few percent of it", "[printer][serial]") {
  for (const double scale : {1.0, 0.96, 1.04}) {
    SerialPrinter p(3'546'900, 9600);
    p.power_on();
    const double bit = 3'546'900.0 / 9600 * scale;
    std::string message = "Hello\r\n";
    message += '\0';
    message += '\xFF';
    const auto t = send(p, 1000, message, bit);
    p.advance(t + 10000);
    CHECK(p.printed() == std::vector<std::uint8_t>{'H', 'e', 'l', 'l', 'o', '\r', '\n', 0x00, 0xFF});
  }
}

TEST_CASE("SerialPrinter: a frame whose stop bit is a space is dropped", "[printer][serial]") {
  SerialPrinter p(1'000'000, 1000);
  p.power_on();
  auto t = send(p, 0, "A", 1000.0, false);
  t = send(p, t + 5000, "B", 1000.0);
  p.advance(t + 5000);
  CHECK(text(p) == "B");
}

TEST_CASE("SerialPrinter: its state round-trips mid-byte", "[printer][serial]") {
  SerialPrinter p(1'000'000, 1000);
  p.power_on();
  p.line(100, false);  // a start bit
  p.line(1100, true);  // bit 0 = 1
  std::vector<std::byte> blob;
  auto w = vitrine::emu::StateArchive::writer(blob);
  p.sync_state(w);
  SerialPrinter q(1'000'000, 1000);
  q.power_on();
  auto r = vitrine::emu::StateArchive::reader(blob);
  q.sync_state(r);
  // bits 1-7 = 0100000 ('A' = 0x41: bit 0 and bit 6), then the stop bit
  q.line(2100, false);
  q.line(7100, true);
  q.line(8100, false);
  q.line(9100, true);
  q.advance(20000);
  CHECK(text(q) == "A");
}

TEST_CASE("Serial printer: a spike shorter than half a start bit prints nothing", "[printer]") {
  SerialPrinter printer(1'000'000, 1000);
  printer.power_on();
  printer.line(1000, false);
  printer.line(1400, true);
  printer.advance(20'000);
  CHECK(printer.printed().empty());
}
