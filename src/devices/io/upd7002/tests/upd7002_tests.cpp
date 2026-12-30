// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/upd7002/upd7002.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Upd7002;

TEST_CASE("uPD7002: reset, channel select and 8-bit timing", "[upd7002][io]") {
  Upd7002 adc;
  CHECK(adc.read(0) == 0xC0);

  adc.channels[2] = 1023;
  adc.write(0, 0x02); // channel 2, 8-bit: 4 ms
  CHECK(adc.read(0) == 0x82);
  for (int us = 0; us < 3999; ++us) {
    CHECK(adc.tick());
  }
  CHECK_FALSE(adc.tick()); // the 4000th tick completes
  CHECK(adc.peek(1) == 0xFF);
  CHECK(adc.peek(2) == 0xC0);
  CHECK(adc.read(1) == 0xFF);
  CHECK(adc.read(2) == 0xC0);
  CHECK(adc.read(0) == 0xF2); // high read restores busy, top two result bits are 3
}

TEST_CASE("uPD7002: 10-bit timing and left-justified result", "[upd7002][io]") {
  Upd7002 adc;
  adc.channels[1] = 0x155; // 341: 10-bit value
  adc.write(0, 0x09);      // channel 1, 10-bit: 10 ms
  for (int us = 0; us < 9999; ++us) {
    CHECK(adc.tick());
  }
  CHECK_FALSE(adc.tick());
  // 341 << 6 = 21824 = 0x5540
  CHECK(adc.peek(1) == 0x55);
  CHECK(adc.peek(2) == 0x40);
  CHECK((adc.read(0) & 0x30) == 0x10); // 10-bit result has top-two bits 01
}

TEST_CASE("uPD7002: one-past-the-register-address wraps and a write stops a conversion", "[upd7002][io]") {
  Upd7002 adc;
  adc.channels[3] = 512;
  adc.write(4, 0x03); // register aliases are reg & 3
  for (int us = 0; us < 3999; ++us) {
    adc.tick();
  }
  adc.write(8, 0x03); // restart channel 3
  for (int us = 0; us < 3999; ++us) {
    CHECK(adc.tick());
  }
  CHECK_FALSE(adc.tick());
  CHECK(adc.peek(1) == 0x80);
  CHECK(adc.peek(2) == 0x00);
}

TEST_CASE("uPD7002: state reload continues the remaining microseconds", "[upd7002][state]") {
  Upd7002 a;
  a.channels[0] = 1023;
  a.write(0, 0x08);
  for (int us = 0; us < 4000; ++us) {
    a.tick();
  }

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);

  Upd7002 b;
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  for (int us = 0; us < 5999; ++us) { // of the 10,000 that ten bits take
    CHECK(b.tick());
  }
  CHECK_FALSE(b.tick());
  CHECK(b.peek(1) == 0xFF);
  CHECK(b.peek(2) == 0xC0);
}
