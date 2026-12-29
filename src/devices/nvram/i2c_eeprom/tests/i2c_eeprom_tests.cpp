// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/i2c_eeprom/i2c_eeprom.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using vitrine::devices::I2cEeprom;

namespace {

// The machine's side of the bus.
struct Bus {
  I2cEeprom& chip;

  void start() const {
    chip.update(true, true);
    chip.update(true, false);
    chip.update(false, false);
  }
  void stop() const {
    chip.update(false, false);
    chip.update(true, false);
    chip.update(true, true);
  }
  // Whether the chip acknowledged it.
  bool send(int byte) const {
    for (int bit = 7; bit >= 0; --bit) {
      const bool level = ((byte >> bit) & 1) != 0;
      chip.update(false, level);
      chip.update(true, level);
      chip.update(false, level);
    }
    chip.update(false, true);
    chip.update(true, true);
    const bool acknowledged = !chip.data();
    chip.update(false, true);
    return acknowledged;
  }
  int receive(bool more) const {
    int byte = 0;
    for (int bit = 0; bit < 8; ++bit) {
      chip.update(true, true);
      byte = byte << 1 | (chip.data() ? 1 : 0);
      chip.update(false, true);
    }
    chip.update(false, !more);
    chip.update(true, !more);
    chip.update(false, !more);
    chip.update(false, true);
    return byte;
  }
};

} // namespace

TEST_CASE("24C02: bytes written come back, a page goes round", "[i2ceeprom]") {
  I2cEeprom chip(0x100);
  const Bus bus{chip};
  bus.start();
  CHECK(bus.send(0xA0));
  CHECK(bus.send(0x16));
  CHECK(bus.send(0x81));
  CHECK(bus.send(0x42));
  CHECK(bus.send(0x18)); // to 10h, the page's start
  bus.stop();
  CHECK(chip.contents()[0x16] == 0x81);
  CHECK(chip.contents()[0x17] == 0x42);
  CHECK(chip.contents()[0x10] == 0x18);

  bus.start();
  CHECK(bus.send(0xA0));
  CHECK(bus.send(0x16));
  bus.start();
  CHECK(bus.send(0xA1));
  CHECK(bus.receive(true) == 0x81);
  CHECK(bus.receive(true) == 0x42);
  CHECK(bus.receive(false) == 0xFF);
  bus.stop();
  CHECK(chip.data());
}

TEST_CASE("24C256: two bytes of address, and another chip's address is left alone", "[i2ceeprom]") {
  I2cEeprom chip(0x8000);
  const Bus bus{chip};
  bus.start();
  CHECK(bus.send(0xA0));
  CHECK(bus.send(0x12));
  CHECK(bus.send(0x34));
  CHECK(bus.send(0x5A));
  bus.stop();
  CHECK(chip.contents()[0x1234] == 0x5A);
  bus.start();
  CHECK_FALSE(bus.send(0x60));
  CHECK_FALSE(bus.send(0x00));
  bus.stop();
}
