// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/cdp1871/cdp1871.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Cdp1871;
using Lines = std::array<std::uint8_t, Cdp1871::kLines>;

constexpr int kWholeScan = Cdp1871::kLines * Cdp1871::kContacts;

void run(Cdp1871& chip, const Lines& lines, int clocks) {
  for (int clock = 0; clock < clocks; ++clock) {
    chip.clock(lines);
  }
}

} // namespace

TEST_CASE("CDP1871 codes", "[cdp1871]") {
  const auto code = Cdp1871::code;
  CHECK(code(0, 0, false, false, false) == '0');
  CHECK(code(0, 1, true, false, false) == '!');
  CHECK(code(1, 4, false, false, false) == ',');
  CHECK(code(1, 4, true, false, false) == '<');
  CHECK(code(2, 1, false, false, false) == 'a');
  CHECK(code(2, 1, true, false, false) == 'A');
  CHECK(code(2, 1, false, false, true) == 'A');
  CHECK(code(2, 1, false, true, false) == 1);
  CHECK(code(2, 0, false, false, false) == '@');
  CHECK(code(2, 0, true, false, false) == '`');
  CHECK(code(5, 3, false, false, false) == '[');
  CHECK(code(5, 3, true, false, false) == '{');
  CHECK(code(6, 0, true, false, false) == ' ');
  CHECK(code(7, 0, false, false, false) == 0x80);
  CHECK(code(10, 7, false, false, false) == 0x9F);
}

TEST_CASE("CDP1871 finds a key, repeats it and lets it go", "[cdp1871]") {
  Cdp1871 chip;
  Lines lines{};
  run(chip, lines, 2 * kWholeScan);
  CHECK_FALSE(chip.data_available());

  lines[4] = 0x08; // S
  run(chip, lines, kWholeScan + 2);
  CHECK(chip.data_available());
  CHECK(chip.repeat());
  CHECK(chip.read() == 's');
  chip.clock(lines);
  CHECK_FALSE(chip.data_available());
  run(chip, lines, 10 * kWholeScan);
  CHECK_FALSE(chip.data_available()); // one code for a key held
  CHECK(chip.repeat());

  lines[4] = 0;
  run(chip, lines, 2);
  CHECK_FALSE(chip.repeat());
  chip.set_shift(true);
  lines[4] = 0x08;
  run(chip, lines, kWholeScan + 2);
  CHECK(chip.read() == 'S');
}

TEST_CASE("CDP1871 takes a second key once the first is up", "[cdp1871]") {
  Cdp1871 chip;
  Lines lines{};
  lines[3] = 0x01; // H
  run(chip, lines, kWholeScan + 2);
  CHECK(chip.read() == 'h');
  lines[3] = 0x03; // and I
  run(chip, lines, kWholeScan + 2);
  CHECK_FALSE(chip.data_available());
  lines[3] = 0x02;
  run(chip, lines, kWholeScan + 2);
  CHECK(chip.data_available());
  CHECK(chip.read() == 'i');
}

TEST_CASE("CDP1871 states round-trip", "[cdp1871]") {
  Cdp1871 first;
  Lines lines{};
  lines[8] = 0x10;
  first.set_control(true);
  run(first, lines, kWholeScan + 2);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);
  Cdp1871 second;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();
  CHECK(second.data_available());
  CHECK(second.read() == first.read());
}
