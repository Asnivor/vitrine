// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ay38900/ay38900.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace {

using vitrine::devices::Ay38900;

constexpr std::uint32_t kBlack = 0xFF000000u;
constexpr std::uint32_t kBlue = 0xFF002DFFu;
constexpr std::uint32_t kRed = 0xFFFF3D10u;
constexpr std::uint32_t kGreen = 0xFF00A756u;
constexpr std::uint32_t kGrey = 0xFFBDACC8u;

// A chip whose ROM's card 1 is solid and card 2 has only its upper left dot.
struct Bench {
  std::array<std::uint8_t, Ay38900::kGromSize> grom{};
  std::array<std::uint16_t, Ay38900::kColumns * Ay38900::kRows> cards{};
  std::unique_ptr<Ay38900> chip;

  Bench() {
    for (std::size_t row = 8; row < 16; ++row) {
      grom[row] = 0xFF;
    }
    grom[16] = 0x80;
    chip = std::make_unique<Ay38900>(grom);
    chip->power_on();
    chip->begin_blanking();
    chip->write(0x2C, 5); // a green border
  }
  void show() {
    chip->write(0x20, 0);
    chip->close_registers();
    REQUIRE(chip->begin_display());
    for (std::size_t row = 0; row < Ay38900::kRows; ++row) {
      chip->fetch_row(row, std::span(cards).subspan(row * Ay38900::kColumns).first<Ay38900::kColumns>());
    }
    chip->end_display();
    chip->begin_blanking();
  }
  // A dot of the cards, in lines.
  [[nodiscard]] std::uint32_t at(int x, int y) const { return chip->pixels()[(24 + 2 * y) * Ay38900::kWidth + 13 + x]; }
};

} // namespace

TEST_CASE("AY-3-8900: cards on the colour stack", "[ay38900]") {
  Bench bench;
  bench.chip->write(0x28, 0);
  bench.chip->write(0x29, 1);
  bench.cards[0] = (1 << 3) | 2;                                       // solid, red
  bench.cards[1] = 0x2000 | (2 << 3) | 2;                              // on the next colour
  bench.cards[2] = 0x1000 | 2 | (7 << 3) | (5 << 6) | 0x2000 | 0x0200; // squares: red, the stack's, green, 5
  bench.show();
  CHECK(bench.at(0, 0) == kRed);
  CHECK(bench.at(7, 7) == kRed);
  CHECK(bench.at(8, 0) == kRed);
  CHECK(bench.at(9, 0) == kBlue);
  CHECK(bench.at(16, 0) == kRed);
  CHECK(bench.at(20, 0) == kBlue);
  CHECK(bench.at(16, 4) == kGreen);
  CHECK(bench.at(20, 4) == kGreen);
  CHECK(bench.at(24, 0) == kBlue); // the stack stays where it was
  CHECK(bench.at(158, 95) == kBlue);
  CHECK(bench.at(159, 95) == kGreen); // the border has the last dot
}

TEST_CASE("AY-3-8900: foreground and background colours", "[ay38900]") {
  Bench bench;
  bench.chip->write(0x21, 0);
  bench.cards[0] = 0x1000 | (2 << 3) | 2; // a dot of red on the ninth colour
  bench.show();
  CHECK(bench.at(0, 0) == kRed);
  CHECK(bench.at(1, 0) == kGrey);
  CHECK(bench.chip->read(0x21) == 0x3FFF); // and reading it brings the stack back
  bench.show();
  CHECK(bench.at(0, 0) != kGrey);
}

TEST_CASE("AY-3-8900: the delays move the cards under the border", "[ay38900]") {
  Bench bench;
  bench.cards[0] = (1 << 3) | 2;
  bench.chip->write(0x30, 3);
  bench.chip->write(0x31, 2);
  bench.show();
  CHECK(bench.chip->row_delay() == 2);
  CHECK(bench.at(2, 2) == kGreen);
  CHECK(bench.at(3, 1) == kGreen);
  CHECK(bench.at(3, 2) == kRed);
  CHECK(bench.at(10, 9) == kRed);
  CHECK(bench.at(11, 9) == kBlack);
  bench.chip->write(0x32, 3); // the first column and row are covered
  bench.show();
  CHECK(bench.at(7, 8) == kGreen);
  CHECK(bench.at(8, 7) == kGreen);
  CHECK(bench.at(8, 8) == kRed);
}

TEST_CASE("AY-3-8900: objects", "[ay38900]") {
  Bench bench;
  constexpr std::uint16_t kOn = 0x300;
  bench.cards[0] = (1 << 3) | 2;
  bench.chip->write(0x00, kOn | 12); // over the first card's right half and the second's left
  bench.chip->write(0x08, 8);
  bench.chip->write(0x10, (1 << 3) | 1);
  bench.chip->write(0x01, kOn | 0x400 | 40); // twice as wide, eight times as high
  bench.chip->write(0x09, 0x300 | 20);
  bench.chip->write(0x11, (1 << 3) | 5);
  bench.show();
  CHECK(bench.at(3, 0) == kRed);
  CHECK(bench.at(4, 0) == kBlue);
  CHECK(bench.at(11, 3) == kBlue);
  CHECK(bench.at(12, 3) == kBlack);
  CHECK(bench.at(4, 4) == kRed); // an object's rows are half a line
  CHECK(bench.at(32, 12) == kGreen);
  CHECK(bench.at(47, 43) == kGreen);
  CHECK(bench.at(48, 43) == kBlack);
  CHECK(bench.at(47, 44) == kBlack);
  CHECK(bench.chip->read(0x18) == 0x3D00); // the first touched a card
  CHECK(bench.chip->read(0x19) == 0x3C00);

  SECTION("behind the cards") {
    bench.chip->write(0x10, 0x2000 | (1 << 3) | 1);
    bench.show();
    CHECK(bench.at(4, 0) == kRed);
    CHECK(bench.at(8, 0) == kBlue);
  }
  SECTION("with each other, and with the border") {
    bench.chip->write(0x18, 0);
    bench.chip->write(0x00, 0x100 | 39); // not seen, but it touches
    bench.chip->write(0x08, 20);
    bench.chip->write(0x02, kOn | 1);
    bench.chip->write(0x0A, 30);
    bench.chip->write(0x12, (1 << 3) | 1);
    bench.show();
    CHECK(bench.chip->read(0x18) == 0x3C02);
    CHECK(bench.chip->read(0x19) == 0x3C01);
    CHECK(bench.chip->read(0x1A) == 0x3E00);
    CHECK(bench.at(31, 12) == kBlack);
  }
}

TEST_CASE("AY-3-8900: two cards for one object, turned over", "[ay38900]") {
  Bench bench;
  bench.chip->write_gram(0, 0x80);
  bench.chip->write_gram(15, 0x01);
  bench.chip->write(0x00, 0x200 | 8);
  bench.chip->write(0x08, 0x80 | 8);
  bench.chip->write(0x10, 0x800 | (1 << 3) | 2); // the pair begins at the even card
  bench.show();
  CHECK(bench.at(0, 0) == kRed);
  CHECK(bench.at(7, 0) == kBlack);
  CHECK(bench.at(0, 7) == kBlack);
  const std::uint32_t* pixels = bench.chip->pixels();
  CHECK(pixels[(24 + 15) * Ay38900::kWidth + 13 + 7] == kRed);
  bench.chip->write(0x08, 0x80 | 0xC00 | 8);
  bench.show();
  CHECK(bench.at(0, 0) == kRed); // turned both ways it is the same
}

TEST_CASE("AY-3-8900: what the processor can reach", "[ay38900]") {
  Bench bench;
  Ay38900& chip = *bench.chip;
  CHECK(chip.interrupt());
  chip.acknowledge();
  CHECK_FALSE(chip.interrupt());
  CHECK(chip.read_grom(8) == 0xFF);

  // nobody wants a picture: everything stays open
  chip.close_registers();
  CHECK_FALSE(chip.begin_display());
  chip.write(0x2C, 1);
  chip.write_gram(5, 0x155);
  CHECK(chip.read_gram(0x205) == 0x55);
  chip.end_display();
  CHECK(bench.at(50, 50) == kBlue);

  chip.begin_blanking();
  chip.write(0x20, 0);
  chip.close_registers();
  chip.write(0x2C, 2);
  CHECK(chip.read(0x2C) == Ay38900::kNothing);
  CHECK(chip.peek(0x2C) == 0x3FF1);
  CHECK(chip.read_gram(5) == 0x55);
  CHECK(chip.begin_display());
  CHECK(chip.read_gram(5) == Ay38900::kNothing);
}
