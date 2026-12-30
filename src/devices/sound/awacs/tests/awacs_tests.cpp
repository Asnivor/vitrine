// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/awacs/awacs.h"

#include <catch2/catch_test_macros.hpp>

#include <array>

using vitrine::devices::Awacs;

TEST_CASE("AWACS: rates, mute and the volume of each side", "[awacs]") {
  constexpr std::uint32_t kControl = 0x00, kCodec = 0x10;
  Awacs chip;
  CHECK(Awacs::kClock / static_cast<std::uint32_t>(chip.divider()) == 44'100);
  chip.write(kControl, 2 << 8);
  CHECK(Awacs::kClock / static_cast<std::uint32_t>(chip.divider()) == 22'050);
  // 1000h left and F000h right, as they lie in memory
  constexpr std::uint32_t kPair = 0x00F0'0010;
  CHECK(chip.play(kPair) == std::array{0, 0}); // mute after a reset
  chip.write(kCodec, 1 << 12);
  CHECK(chip.play(kPair) == std::array{0x1000, -0x1000});
  chip.write(kCodec, 2 << 12 | 15 << 6 | 0); // the left side off
  CHECK(chip.play(kPair) == std::array{0, -0x1000});
}
