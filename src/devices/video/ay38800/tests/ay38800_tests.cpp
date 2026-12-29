// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ay38800/ay38800.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace {

using vitrine::devices::Ay38800;

struct Chip {
  std::array<std::uint8_t, Ay38800::kCharactersSize> characters{};
  std::array<std::uint8_t, Ay38800::kRamSize> ram{};
  Ay38800 chip{characters};

  [[nodiscard]] std::uint32_t at(int x, int line) const {
    return chip.pixels()[static_cast<std::size_t>(line * Ay38800::kWidth + x)];
  }
};

constexpr std::uint32_t kGreen = 0xFF00A756u;
constexpr std::uint32_t kWhite = 0xFFFFFCFFu;
constexpr std::uint32_t kRed = 0xFFFF3D10u;
constexpr int kTop = 20;
constexpr int kTable = 55;

} // namespace

TEST_CASE("AY-3-8800: characters on the left", "[ay38800]") {
  Chip chip;
  chip.characters[1 * 8 + 2] = 0x20; // its leftmost dot
  chip.ram[1] = 1;
  chip.chip.draw(chip.ram);
  CHECK(chip.at(18 + 6, kTop + 4) == kWhite);
  CHECK(chip.at(18 + 6, kTop + 5) == kWhite);
  CHECK(chip.at(18 + 6, kTop + 6) == kGreen);
  CHECK(chip.at(18 + 7, kTop + 4) == kGreen);
}

TEST_CASE("AY-3-8800: the table has text, cards and blocks", "[ay38800]") {
  Chip chip;
  chip.characters[0x35 * 8] = 0x20; // a five
  chip.characters[0x1D * 8] = 0x01; // the second suit
  chip.ram[0x48] = 0x35;
  chip.ram[0x49] = 0x55;
  chip.ram[0x4A] = 0xC0;
  chip.chip.draw(chip.ram);
  CHECK(chip.at(kTable + 1, kTop + 16) == kWhite); // text: in the lower half
  CHECK(chip.at(kTable + 1, kTop) == kGreen);
  CHECK(chip.at(kTable + 9, kTop) == kRed);
  CHECK(chip.at(kTable + 9 + 1, kTop) == kWhite); // the card's value
  CHECK(chip.at(kTable + 9 + 6, kTop + 16) == kWhite);
  CHECK(chip.at(kTable + 18, kTop) == kWhite);
  CHECK(chip.at(kTable + 18, kTop + 31) == kWhite);
  CHECK(chip.at(kTable + 18, kTop + 32) == kGreen);
}

TEST_CASE("AY-3-8800: the tone's halves", "[ay38800]") {
  Chip chip;
  const auto levels = [&](std::uint8_t value) {
    chip.ram[0x96] = value;
    chip.chip.begin_field();
    std::string out;
    for (int step = 0; step < 12; ++step) {
      out += chip.chip.step_sound(chip.ram) ? '1' : '0';
    }
    return out;
  };
  CHECK(levels(0) == "000000000000");
  CHECK(levels(1) == "011001100110");
  CHECK(levels(2) == "000111100001");
}
