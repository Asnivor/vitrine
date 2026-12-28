// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mos6702/mos6702.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Mos6702;

TEST_CASE("MOS 6702: reset and even/odd write lockstep", "[mos6702][io]") {
  Mos6702 chip;
  CHECK(chip.read() == 0xD6); // the reset answer
  chip.write(0x01);           // odd out of turn
  CHECK(chip.read() == 0xD6);
  chip.write(0x00); // even
  chip.write(0x01); // odd
  CHECK(chip.read() == 0xC6);
  chip.write(0xFF); // odd out of turn
  CHECK(chip.read() == 0xC6);

  chip.reset();
  CHECK(chip.read() == 0xD6);
  chip.write(0);
  chip.write(1);
  CHECK(chip.read() == 0xC6);
  chip.write(2);
  chip.write(3);
  CHECK(chip.read() == 0x56);
  chip.write(4);
  chip.write(5);
  CHECK(chip.read() == 0x44);
  chip.write(6);
  chip.write(7);
  CHECK(chip.read() == 0xD6);
}

TEST_CASE("MOS 6702: state reload continues an odd write", "[mos6702][state]") {
  Mos6702 a;
  a.write(0);
  a.write(1);
  a.write(2);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  a.sync_state(writer);
  a.write(3);
  CHECK(a.read() == 0x56);

  Mos6702 b;
  auto reader = vitrine::emu::StateArchive::reader(state);
  b.sync_state(reader);
  b.write(3);
  CHECK(b.read() == 0x56);
  b.write(4);
  b.write(5);
  CHECK(b.read() == 0x44);
}
