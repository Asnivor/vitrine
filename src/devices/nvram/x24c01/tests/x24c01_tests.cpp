// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/x24c01/x24c01.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::X24c01;

namespace {

struct Wires {
  X24c01 chip;

  void start() {
    chip.update(false, true);
    chip.update(true, true);
    chip.update(true, false);
    chip.update(false, false);
  }
  void stop() {
    chip.update(false, false);
    chip.update(true, false);
    chip.update(true, true);
  }
  bool send(std::uint8_t value) { // whether it was acknowledged
    for (int bit = 7; bit >= 0; --bit) {
      const bool on = (value >> bit & 1) != 0;
      chip.update(false, on);
      chip.update(true, on);
      chip.update(false, on);
    }
    chip.update(true, true);
    const bool acknowledged = !chip.data();
    chip.update(false, true);
    return acknowledged;
  }
  std::uint8_t receive(bool more) {
    unsigned value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      chip.update(true, true);
      value = value << 1 | (chip.data() ? 1U : 0U);
      chip.update(false, true);
    }
    chip.update(false, !more);
    chip.update(true, !more);
    chip.update(false, !more);
    return static_cast<std::uint8_t>(value);
  }
};

} // namespace

TEST_CASE("X24C01: bytes there and back", "[x24c01]") {
  Wires wires;
  wires.start();
  CHECK(wires.send(0x12 << 1));
  CHECK(wires.send(0xA5));
  CHECK(wires.send(0x3C));
  wires.stop();
  CHECK(wires.chip.contents()[0x12] == 0xA5);
  CHECK(wires.chip.contents()[0x13] == 0x3C);
  wires.start();
  CHECK(wires.send(0x12 << 1 | 1));
  CHECK(wires.receive(true) == 0xA5);
  CHECK(wires.receive(false) == 0x3C);
  wires.stop();
}
