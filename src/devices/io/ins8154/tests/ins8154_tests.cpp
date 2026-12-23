// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8154/ins8154.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Ins8154;

TEST_CASE("INS8154 ports", "[ins8154]") {
  Ins8154 chip;
  // all inputs at reset
  CHECK(chip.read(0x20, 0x5A, 0xA5) == 0x5A);
  CHECK(chip.read(0x21, 0x5A, 0xA5) == 0xA5);
  CHECK(chip.output(Ins8154::Port::B) == 0xFF);

  chip.write(0x23, 0x0F); // B0-B3 out
  chip.write(0x21, 0x36);
  CHECK(chip.output(Ins8154::Port::B) == 0xF6);
  CHECK(chip.read(0x21, 0x00, 0xA0) == 0xA6);
  CHECK(chip.read(0x09, 0x00, 0x00) == 0x80);
  CHECK(chip.read(0x08, 0x00, 0x00) == 0x00);
  CHECK(chip.read(0x0F, 0x00, 0x80) == 0x80);

  chip.write(0x18, 0); // set B0
  CHECK(chip.output(Ins8154::Port::B) == 0xF7);
  chip.write(0x0A, 0); // clear B2
  CHECK(chip.output(Ins8154::Port::B) == 0xF3);
}

TEST_CASE("INS8154 state", "[ins8154]") {
  Ins8154 chip;
  chip.write(0x22, 0xF0);
  chip.write(0x20, 0x90);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  chip.sync_state(writer);
  chip.reset();
  auto reader = vitrine::emu::StateArchive::reader(saved);
  chip.sync_state(reader);
  CHECK(chip.output(Ins8154::Port::A) == 0x9F);
}
