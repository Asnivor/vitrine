// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/scc68070/scc68070.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

using vitrine::devices::Scc68070;
using vitrine::devices::scc68070_cycles;

TEST_CASE("SCC68070 timer runs over, loads itself and interrupts at its level", "[scc68070]") {
  Scc68070 chip(15'000'000);
  chip.write(0x2045, 0x05);
  chip.write(0x2022, 0xFF);
  chip.write(0x2023, 0xFE); // two counts of 96 cycles
  chip.write(0x2024, 0xFF);
  chip.write(0x2025, 0xFF);
  chip.run(95);
  CHECK(chip.level() == 0);
  chip.run(1);
  CHECK(chip.level() == 5);
  CHECK((chip.read(0x2020) & 0x80) != 0);
  CHECK(chip.acknowledge(5) == std::uint8_t{0x3D});
  CHECK(chip.level() == 0);
  chip.run(191);
  CHECK(chip.level() == 0);
  chip.run(1);
  CHECK(chip.level() == 5);
}

TEST_CASE("SCC68070 lines: the held ones have their device's vector, the kept ones the chip's", "[scc68070]") {
  Scc68070 chip(15'000'000);
  chip.set_line(Scc68070::Line::In4, true);
  CHECK(chip.level() == 4);
  CHECK_FALSE(chip.acknowledge(4).has_value());
  CHECK(chip.level() == 4);
  chip.set_line(Scc68070::Line::In4, false);
  CHECK(chip.level() == 0);

  chip.write(0x1001, 0x31); // INT1 at 3, INT2 at 1
  chip.set_int1(true);
  chip.set_int1(false);
  CHECK(chip.level() == 3);
  CHECK(chip.acknowledge(3) == std::uint8_t{0x3B});
  CHECK(chip.level() == 0);
  chip.set_int2(true);
  CHECK(chip.level() == 1);
  chip.write(0x1001, 0x39);
  CHECK(chip.level() == 0);
}

TEST_CASE("SCC68070 UART sends in the time that its speed needs", "[scc68070]") {
  Scc68070 chip(15'000'000);
  chip.write(0x2011, 0x13); // eight bits, no parity
  chip.write(0x2015, 0x77);
  chip.write(0x2017, 0x04); // the sender on
  CHECK((chip.read(0x2013) & 0x0C) == 0x0C);
  chip.write(0x2019, 'A');
  CHECK((chip.read(0x2013) & 0x0C) == 0x04);
  chip.run(256 * 4 * 9);
  CHECK((chip.read(0x2013) & 0x08) == 0);
  chip.run(256 * 4 * 3);
  CHECK((chip.read(0x2013) & 0x0C) == 0x0C);
}

TEST_CASE("SCC68070 I2C bus: nobody answers", "[scc68070]") {
  Scc68070 chip(15'000'000);
  chip.write(0x2009, 1);
  chip.write(0x2007, 8);
  chip.write(0x2001, 0xA0);
  chip.write(0x2005, 0xF8);
  CHECK((chip.read(0x2005) & 0x10) != 0);
  chip.run(20'000);
  CHECK((chip.read(0x2005) & 0x10) == 0);
  CHECK((chip.read(0x2005) & 0x01) != 0);
}

TEST_CASE("SCC68070 DMA registers", "[scc68070]") {
  Scc68070 chip(15'000'000);
  chip.write(0x400D, 0x12);
  chip.write(0x400E, 0x34);
  chip.write(0x400F, 0x56);
  chip.write(0x400A, 0x04);
  chip.write(0x4005, 0x80);
  CHECK(chip.dma(0).memory == 0x123456);
  CHECK(chip.dma(0).count == 0x400);
  CHECK(chip.dma(0).to_memory());
  chip.write(0x4007, 0x8B); // begun, and an interrupt at level 3
  CHECK(chip.level() == 3);
  chip.write(0x4000, 0x80);
  CHECK(chip.level() == 0);
  CHECK(chip.dma(1).memory == 0);
}

TEST_CASE("SCC68070 cycles", "[scc68070]") {
  const std::array<std::uint32_t, 8> data = {0, 5};
  CHECK(scc68070_cycles(0x4E71, 0, data) == 7);       // NOP
  CHECK(scc68070_cycles(0x3010, 0, data) == 11);      // MOVE.W (A0),D0
  CHECK(scc68070_cycles(0x20C0, 0, data) == 15);      // MOVE.L D0,(A0)+
  CHECK(scc68070_cycles(0x6002, 0, data) == 13);      // BRA.S
  CHECK(scc68070_cycles(0xE348, 0, data) == 16);      // LSL.W #1,D0
  CHECK(scc68070_cycles(0xE368, 0, data) == 28);      // LSL.W D1,D0
  CHECK(scc68070_cycles(0x48E7, 0xC0C0, data) == 67); // MOVEM.L of four to -(A7)
  CHECK(scc68070_cycles(0x4E75, 0, data) == 15);      // RTS
}
