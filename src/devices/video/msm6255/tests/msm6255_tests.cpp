// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/msm6255/msm6255.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

using vitrine::devices::Msm6255;

namespace {

void set(Msm6255& chip, Msm6255::Register which, std::uint8_t value) {
  chip.write_index(which);
  chip.write_data(value);
}

} // namespace

TEST_CASE("MSM6255: graphics from the start address, both halves", "[msm6255]") {
  Msm6255 chip;
  set(chip, Msm6255::kMode, Msm6255::kGraphics | Msm6255::kDisplayOn);
  set(chip, Msm6255::kPitch, 0x07);
  set(chip, Msm6255::kAcross, 1); // two bytes
  set(chip, Msm6255::kDown, 3);   // four lines in each half
  set(chip, Msm6255::kStartLow, 0x10);
  CHECK(chip.lines() == 8);
  std::vector<std::uint8_t> memory(64, 0);
  memory[0x10] = 0x81;
  memory[0x10 + 5 * 2 + 1] = 0xF0;
  std::array<std::uint8_t, 20> dots{};
  chip.draw_line(0, memory, dots);
  CHECK(dots == std::array<std::uint8_t, 20>{1, 0, 0, 0, 0, 0, 0, 1});
  chip.draw_line(5, memory, dots);
  CHECK(dots == std::array<std::uint8_t, 20>{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1});
  set(chip, Msm6255::kMode, Msm6255::kGraphics);
  chip.draw_line(0, memory, dots);
  CHECK(std::ranges::count(dots, 1) == 0);
}

TEST_CASE("MSM6255: text with a cursor that blinks", "[msm6255]") {
  Msm6255 chip;
  set(chip, Msm6255::kMode, Msm6255::kDisplayOn | Msm6255::kCursorOn | Msm6255::kCursorBlinks | Msm6255::kFastBlink);
  set(chip, Msm6255::kPitch, 0x75); // six dots by eight
  set(chip, Msm6255::kAcross, 3);
  set(chip, Msm6255::kDown, 0);
  set(chip, Msm6255::kCursorShape, 0x77);
  set(chip, Msm6255::kCursorLow, 5); // the second row's second character
  CHECK(chip.lines() == 16);
  std::vector<std::uint8_t> memory(256, 0);
  memory[5 << 4 | 2] = 0xFC;
  std::array<std::uint8_t, 24> dots{};
  chip.draw_line(10, memory, dots);
  CHECK(std::ranges::count(dots, 1) == 6);
  CHECK(dots[6] == 1);
  chip.draw_line(15, memory, dots);
  CHECK(std::ranges::count(dots, 1) == 6);
  for (int frame = 0; frame < 16; ++frame) {
    chip.end_frame();
  }
  chip.draw_line(15, memory, dots);
  CHECK(std::ranges::count(dots, 1) == 0);
}

TEST_CASE("MSM6255: the mode and the lines of a half can't be read back", "[msm6255]") {
  Msm6255 chip;
  set(chip, Msm6255::kMode, 0x7F);
  CHECK(chip.read_data() == 0);
  set(chip, Msm6255::kAcross, 0xFF);
  CHECK(chip.read_data() == 0x7F);
}
