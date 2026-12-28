// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME src/devices/bus/hp80_io/82937.cpp and src/devices/machine/1mb5.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/hp82937/hp82937.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::devices::AmigoDrive;
using vitrine::devices::Hp82937;

namespace {

std::vector<std::uint8_t> program(const std::vector<std::uint8_t>& bytes) {
  std::vector<std::uint8_t> rom(2048, 0);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    rom[i] = bytes[i];
  }
  return rom;
}

} // namespace

TEST_CASE("HP82937 computer registers: OB full and IB taken", "[hp82937]") {
  AmigoDrive unit(0);
  const std::vector<std::uint8_t> rom(2048, 0);
  Hp82937 card(rom, unit, 1'000'000);
  card.reset();

  CHECK(card.read(0) == 0x00);
  card.write(1, 0xA5);
  CHECK((card.read(0) & 0x80) != 0); // bit 7 is OB: set by the computer
  CHECK(card.read(1) == 0x00);       // no IB yet
  CHECK((card.read(0) & 0x01) == 0);

  // Regulate reset and attention with control; address 21 and system controller are the switches.
  card.write(0, 0x80);
  card.write(0, 0x00);
  CHECK(card.read(0) == 0x80);
}

TEST_CASE("HP82937 status bit 0 raises service once and can be cleared", "[hp82937]") {
  AmigoDrive unit(0);
  const auto rom = program({0x23, 0x01, 0x90}); // MOV A,#1; MOVX @R0,A
  Hp82937 card(rom, unit, 1'000'000);
  card.reset();
  card.interrupts_enabled();
  card.run(1'000);

  CHECK(card.service());
  CHECK((card.read(0) & 0x01) == 0); // the computer reads there whether a byte waits for it
  card.clear_service();
  CHECK_FALSE(card.service());
}

TEST_CASE("HP82937 halt follows an OB full/status while IB is empty", "[hp82937]") {
  AmigoDrive unit(0);
  const auto rom = program({0x23, 0x80, 0x90, 0xB9, 0x01, 0x81}); // status 0x80, then read OB
  Hp82937 card(rom, unit, 1'000'000);
  card.reset();
  card.interrupts_enabled();
  card.run(1'000);
  card.write(1, 0x5A);

  // The status enables halt and the output byte makes the wait full.
  CHECK(card.halt());
  card.run(100'000);
  CHECK_FALSE(card.halt());
}

TEST_CASE("HP82937 reset and state round-trip stop and continue the 8049", "[hp82937]") {
  AmigoDrive unit(0);
  const auto rom = program({0x23, 0x01, 0x90});
  Hp82937 a(rom, unit, 1'000'000);
  a.reset();
  a.interrupts_enabled();
  a.run(1'000);
  CHECK(a.service());

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  a.sync_state(writer);

  AmigoDrive other_unit(0);
  Hp82937 b(rom, other_unit, 1'000'000);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  b.sync_state(reader);
  CHECK(b.service());
  b.clear_service();
  b.reset();
  CHECK_FALSE(b.service());
  CHECK_FALSE(b.halt());
}
