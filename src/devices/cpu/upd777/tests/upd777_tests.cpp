// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/upd777/upd777.h"
#include "devices/cpu/upd777/upd777_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <set>

using namespace vitrine;
using devices::Upd777;

namespace {

constexpr std::size_t kPixelsLine = static_cast<std::size_t>(Upd777::kWidth);

// Puts words where the counter comes to them, one after the other from the start of the ROM.
void load(Upd777& chip, std::initializer_list<int> words) {
  std::uint16_t at = 1;
  for (const int word : words) {
    chip.program()[at] = static_cast<std::uint16_t>(word);
    at = Upd777::after(at);
  }
}
void run(Upd777& chip, int steps) {
  for (int step = 0; step < steps; ++step)
    chip.step();
}

// Every character is a block of seven by seven.
void fill_patterns(Upd777& chip) { std::ranges::fill(chip.patterns(), std::uint8_t{0xFF}); }

// A sprite's four bytes, in the first place.
void show(Upd777& chip, std::array<int, 4> sprite) {
  for (std::size_t index = 0; index < sprite.size(); ++index)
    chip.ram()[index] = static_cast<std::uint8_t>(sprite[index]);
}

std::uint8_t pixel(const Upd777& chip, int dot, int line, int part = 0) {
  return chip.pixels()[static_cast<std::size_t>(line) * kPixelsLine +
                       static_cast<std::size_t>((dot - 10) * Upd777::kDotPixels + part)];
}

} // namespace

TEST_CASE("uPD777: the counter comes to 127 places of a page", "[upd777]") {
  std::set<std::uint16_t> seen;
  std::uint16_t at = 0x480;
  for (int step = 0; step < 127; ++step) {
    seen.insert(at);
    at = Upd777::after(at);
    CHECK((at & 0x780) == 0x480);
  }
  CHECK(at == 0x480);
  CHECK(seen.size() == 127);
  CHECK_FALSE(seen.contains(0x4FF));
}

TEST_CASE("uPD777: sums skip on a carry in the memory, and a skipped word takes its time", "[upd777]") {
  Upd777 chip;
  load(chip, {0x59C, 0x57F, 0x101, 0x655, 0x62A}); // H = 1Ch; 7Fh to M; M + 1; A1 = 55h, skipped; A1 = 2Ah
  run(chip, 5);
  CHECK(chip.ram()[0x1C * 4] == 0);
  CHECK(chip.a()[0] == 0); // the last one is still to come
  run(chip, 1);
  CHECK(chip.a()[0] == 0x2A);
}

TEST_CASE("uPD777: a call returns to the word after it, from three deep", "[upd777]") {
  Upd777 chip;
  load(chip, {0xC80, 0x601}); // calls 080h, then A1 = 1
  chip.program()[0x080] = 0xD00;
  chip.program()[0x081] = 0x020;
  chip.program()[0x100] = 0xD80;
  chip.program()[0x101] = 0x020;
  chip.program()[0x180] = 0x682; // A2 = 2
  chip.program()[0x181] = 0x020;
  run(chip, 8);
  CHECK(chip.depth() == 0);
  CHECK(chip.a()[1] == 2);
  run(chip, 1);
  CHECK(chip.a()[0] == 1);
}

TEST_CASE("uPD777: a jump by the memory's value", "[upd777]") {
  Upd777 chip;
  load(chip, {0x505, 0x403}); // 5 to M; to the 32 places of the upper half
  run(chip, 3);
  CHECK(chip.pc() == (0x400 | 5 << 2 | 3));
}

TEST_CASE("uPD777: the keys that the strobes ask for", "[upd777]") {
  Upd777 chip;
  std::array<std::uint8_t, 16> keys{};
  keys[0b1110] = 0x41;
  chip.set_keys(keys);
  load(chip, {0x029, 0x029, 0x029, 0x028, 0x448, 0x500});
  run(chip, 6);
  CHECK_FALSE(chip.take_polled());
  run(chip, 1);
  CHECK(chip.ram()[0] == 0x41);
  CHECK(chip.take_polled());
}

TEST_CASE("uPD777: a dial's input is high up to its row", "[upd777]") {
  Upd777 chip;
  chip.set_dial(1, 10);
  int high = 0;
  for (int line = 0; line < Upd777::kLines; ++line) {
    std::uint16_t& word = chip.program()[chip.pc()];
    word = 0x034; // skips while it is
    chip.step();
    word = 0;
    high += chip.skips() ? 1 : 0;
    run(chip, Upd777::kLineSteps - 1);
  }
  CHECK(high == Upd777::kBlankLines + 40);
}

TEST_CASE("uPD777: sprites", "[upd777]") {
  Upd777 chip;
  fill_patterns(chip);
  std::ranges::fill(chip.program(), std::uint16_t{0x008}); // each step lists the sprite at H = 0
  chip.program()[0] = 0;

  SECTION("a character stands seven dots wide in its column") {
    show(chip, {0 << 1, 20, 0, 3 << 1});
    run(chip, Upd777::kFrameSteps);
    CHECK(pixel(chip, 19, 0) == 0);
    CHECK(pixel(chip, 20, 0) == 64 + 3);
    CHECK(pixel(chip, 26, 0) == 64 + 3);
    CHECK(pixel(chip, 27, 0) == 0);
  }
  SECTION("a wide one goes on to its end") {
    show(chip, {1, 20, 0x71, 3 << 1});
    run(chip, Upd777::kFrameSteps);
    CHECK(pixel(chip, 18, 0) == 0);
    CHECK(pixel(chip, 19, 0) == 64 + 8 + 3);
    CHECK(pixel(chip, 76, 0) == 64 + 8 + 3);
    CHECK(pixel(chip, 77, 0) == 0);
  }
  SECTION("the eighth of eight isn't shown") {
    show(chip, {0, 20, 7, 3 << 1});
    run(chip, Upd777::kFrameSteps);
    CHECK(std::ranges::count(chip.pixels(), std::uint8_t{0}) == static_cast<std::ptrdiff_t>(chip.pixels().size()));
  }
  SECTION("slanted edges: the two kinds go to the right and to the left") {
    chip.set_slanted(std::array<std::uint8_t, 1>{0});
    show(chip, {0, 20, 0, 3 << 1});
    run(chip, Upd777::kFrameSteps);
    CHECK(pixel(chip, 20, 1, 1) == 0);
    CHECK(pixel(chip, 20, 1, 2) == 64 + 3);
    CHECK(pixel(chip, 27, 1, 1) == 64 + 3); // the other side goes on for as much
    CHECK(pixel(chip, 27, 1, 2) == 0);
    chip.ram()[2] = 1;
    run(chip, Upd777::kFrameSteps);
    CHECK(pixel(chip, 20, 1, 3) == 0);
    CHECK(pixel(chip, 20, 1, 4) == 64 + 3);
    CHECK(pixel(chip, 27, 1, 3) == 64 + 3);
  }
}

TEST_CASE("uPD777: the gun sees a sprite while it is asked for", "[upd777]") {
  Upd777 chip;
  fill_patterns(chip);
  std::ranges::fill(chip.program(), std::uint16_t{0x008});
  chip.program()[0] = 0;
  chip.program()[1] = 0x450; // GPE
  show(chip, {0, 20, 0, 3 << 1});
  const auto sees = [&chip](int dot) {
    chip.power_on();
    show(chip, {0, 20, 0, 3 << 1});
    chip.aim((dot - 10) * Upd777::kDotPixels, 2, true);
    run(chip, Upd777::kFrameSteps);
    chip.set_pc(2);
    chip.program()[2] = 0x004;
    chip.step();
    chip.program()[2] = 0x008;
    return chip.skips();
  };
  CHECK(sees(22));
  CHECK_FALSE(sees(40));
}

TEST_CASE("uPD777: a tone's length", "[upd777]") {
  Upd777 chip;
  load(chip, {0x60B, 0x308}); // FLS = 11: ten half lines high, ten low
  run(chip, 3);
  int changes = 0;
  int last = chip.sound();
  for (int step = 0; step < 200 * Upd777::kLineSteps; ++step) {
    chip.step();
    changes += chip.sound() != last ? 1 : 0;
    last = chip.sound();
  }
  CHECK(changes == 40);
}

TEST_CASE("uPD777: the disassembler", "[upd777]") {
  using devices::disassemble_upd777;
  CHECK(disassemble_upd777(0xC80, 0x400) == "js $080");
  CHECK(disassemble_upd777(0x880, 0x400) == "jp $480");
  CHECK(disassemble_upd777(0x2A8, 0) == "sk not M=A1, L=0");
  CHECK(disassemble_upd777(0x3BD, 0) == "M-A2->M sk, L=1");
  CHECK(disassemble_upd777(0x448, 0) == "set KIE, A11=0");
  CHECK(disassemble_upd777(0x034, 0) == "sk PD2=1");
}
