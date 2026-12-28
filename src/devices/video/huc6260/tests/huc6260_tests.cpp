// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/video/huc6260/huc6260.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::devices::HuC6260;

TEST_CASE("HuC6260 high byte access advances the palette address", "[pcengine][huc6260]") {
  HuC6260 encoder;
  encoder.write(2, 255);
  encoder.write(3, 1);
  encoder.write(4, 0x38);
  CHECK(encoder.colour(511) == 0xffff0000);
  encoder.write(5, 1);
  CHECK(encoder.address_ == 0);
  encoder.write(2, 255);
  encoder.write(3, 1);
  CHECK(encoder.read(4) == 0x38);
  CHECK(encoder.read(5) == 255);
  CHECK(encoder.read(5) == 254);
  CHECK(encoder.address_ == 1);
}

TEST_CASE("HuC6260 mixed clocks and monochrome", "[pcengine][huc6260]") {
  HuC6260 encoder;
  encoder.palette_[1] = 7;
  encoder.palette_[2] = 0x1c0;
  std::array<std::uint16_t, 2> dots{1, 2};
  std::array<std::uint32_t, 8> output{};
  CHECK(encoder.lines() == 262);
  for (int mode = 0; mode < 4; ++mode) {
    encoder.write(0, static_cast<std::uint8_t>(mode));
    encoder.render(dots, output);
    int split = mode == 0 ? 4 : mode == 1 ? 3 : 2;
    CHECK(output[split - 1] == 0xff0000ff);
    CHECK(output[split] == 0xff00ff00);
  }
  encoder.write(0, 0x84);
  CHECK(encoder.lines() == 263);
  CHECK(encoder.colour(1) == 0xff1d1d1d);
}
} // namespace
