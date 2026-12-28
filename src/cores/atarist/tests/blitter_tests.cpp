// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/blitter.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::cores::atarist {
TEST_CASE("Mega ST shared blit yields after 64 transfers", "[atarist]") {
  std::array<std::uint8_t, 256> ram{};
  Blitter chip;
  const auto word = [&](int reg, int data) {
    chip.write(reg, static_cast<std::uint8_t>(data >> 8));
    chip.write(reg + 1, static_cast<std::uint8_t>(data));
  };
  word(Blitter::kWidth, 33);
  word(Blitter::kHeight, 1);
  word(Blitter::kSourceX, 2);
  word(Blitter::kDestinationX, 2);
  word(Blitter::kDestination + 2, 128);
  word(Blitter::kFirst, 0xffff);
  word(Blitter::kMiddle, 0xffff);
  word(Blitter::kLast, 0xff00);
  chip.write(Blitter::kHop, 2);
  chip.write(Blitter::kLop, 3);
  ram[0] = 0x95;
  ram[64] = 0x46;
  ram[193] = 0xad;
  chip.write(Blitter::kControl, 0x80);
  for (int i = 0; i < 64; ++i) {
    REQUIRE(chip.owns_bus());
    chip.transfer(ram);
  }
  CHECK(ram[128] == 0x95);
  for (int i = 0; i < 64; ++i) {
    REQUIRE_FALSE(chip.owns_bus());
    chip.cpu_access();
  }
  for (int i = 0; i < 3; ++i) {
    REQUIRE(chip.owns_bus());
    chip.transfer(ram);
  }
  CHECK_FALSE(chip.busy());
  CHECK(ram[192] == 0x46);
  CHECK(ram[193] == 0xad);
}

TEST_CASE("A shared blit that is started again goes on with the word in hand", "[atarist]") {
  // Source, destination read and write: 64 transfers end inside the 22nd word.
  std::array<std::uint8_t, 256> ram{};
  for (int i = 0; i < 128; ++i) {
    ram[i] = static_cast<std::uint8_t>(i * 7 + 1);
    ram[128 + i] = static_cast<std::uint8_t>(i * 5 + 3);
  }
  auto expected = ram;
  for (int i = 0; i < 80; ++i) {
    expected[128 + i] ^= ram[i];
  }
  Blitter chip;
  const auto word = [&](int reg, int data) {
    chip.write(reg, static_cast<std::uint8_t>(data >> 8));
    chip.write(reg + 1, static_cast<std::uint8_t>(data));
  };
  word(Blitter::kWidth, 40);
  word(Blitter::kHeight, 1);
  word(Blitter::kSourceX, 2);
  word(Blitter::kDestinationX, 2);
  word(Blitter::kDestination + 2, 128);
  word(Blitter::kFirst, 0xffff);
  word(Blitter::kMiddle, 0xffff);
  word(Blitter::kLast, 0xffff);
  chip.write(Blitter::kHop, 2);
  chip.write(Blitter::kLop, 6);
  chip.write(Blitter::kControl, 0x80);
  while (chip.busy()) {
    while (chip.owns_bus()) {
      chip.transfer(ram);
    }
    if (chip.busy()) {
      chip.write(Blitter::kControl, chip.read(Blitter::kControl) | 0x80); // bset #7, as TOS does it
    }
  }
  CHECK(ram == expected);
}
} // namespace vitrine::cores::atarist
