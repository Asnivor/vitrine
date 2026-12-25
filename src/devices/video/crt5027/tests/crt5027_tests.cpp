// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/crt5027/crt5027.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

TEST_CASE("CRT 5027 registers, scrolling and cursor", "[crt5027]") {
  vitrine::devices::Crt5027 chip;
  chip.reset();
  CHECK_FALSE(chip.running());
  // the Compucolor II's PROM
  constexpr std::array<std::uint8_t, 7> kProm = {0x5C, 0x79, 0x3B, 0x9F, 0x06, 0x0C, 0x1F};
  for (std::size_t reg = 0; reg < kProm.size(); ++reg) {
    chip.write(static_cast<int>(reg), kProm[reg]);
  }
  chip.write(0x0E, 0);
  CHECK(chip.running());
  CHECK(chip.line_characters() == 93);
  CHECK(chip.frame_lines() == 268);
  CHECK(chip.columns() == 64);
  CHECK(chip.rows() == 32);
  CHECK(chip.lines_per_row() == 8);
  CHECK(chip.top_row() == 0);

  chip.write(0x0B, 0);
  CHECK(chip.top_row() == 1);
  chip.write(0x06, 0x1E);
  CHECK(chip.top_row() == 31);
  chip.write(0x0B, 0);
  CHECK(chip.top_row() == 0);

  chip.write(0x0C, 12);
  chip.write(0x0D, 7);
  CHECK(chip.cursor_column() == 12);
  CHECK(chip.cursor_row() == 7);
  CHECK(chip.read(0x08) == 7);
  CHECK(chip.read(0x09) == 12);
}
