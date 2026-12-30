// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i2c_registers/i2c_registers.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::I2cRegisters;

namespace {

struct Bus {
  I2cRegisters& chip;
  void lines(bool clock, bool data) { chip.set_lines(clock, data); }
  void start() {
    lines(true, true);
    lines(true, false);
    lines(false, false);
  }
  void stop() {
    lines(false, false);
    lines(true, false);
    lines(true, true);
  }
  // True when it was acknowledged.
  bool send(std::uint8_t value) {
    for (int bit = 7; bit >= 0; --bit) {
      const bool one = ((value >> bit) & 1) != 0;
      lines(false, one);
      lines(true, one);
      lines(false, one);
    }
    lines(false, true);
    lines(true, true);
    const bool answered = chip.drives_low();
    lines(false, true);
    return answered;
  }
  std::uint8_t receive(bool more) {
    int value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      lines(true, true);
      value = value << 1 | (chip.drives_low() ? 0 : 1);
      lines(false, true);
    }
    lines(false, !more);
    lines(true, !more);
    lines(false, !more);
    lines(false, true);
    return static_cast<std::uint8_t>(value);
  }
};

} // namespace

TEST_CASE("I2C registers: written one after another, read back, and left alone by others", "[i2c]") {
  I2cRegisters chip(0x29);
  chip.power_on();
  chip.set_fixed(0, 0x41);
  Bus bus{chip};
  bus.start();
  CHECK_FALSE(bus.send(0x44 << 1)); // another chip's address
  bus.stop();
  bus.start();
  CHECK(bus.send(0x29 << 1));
  CHECK(bus.send(0)); // the first register, which can't be written
  CHECK(bus.send(0x99));
  CHECK(bus.send(0xA5));
  CHECK(bus.send(0x3C));
  bus.stop();
  CHECK(chip.get(0) == 0x41);
  CHECK(chip.get(1) == 0xA5);
  CHECK(chip.get(2) == 0x3C);
  bus.start();
  CHECK(bus.send(0x29 << 1));
  CHECK(bus.send(1));
  bus.start();
  CHECK(bus.send(0x29 << 1 | 1));
  CHECK(bus.receive(true) == 0xA5);
  CHECK(bus.receive(false) == 0x3C);
  bus.stop();
}
