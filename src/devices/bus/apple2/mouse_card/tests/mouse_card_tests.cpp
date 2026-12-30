// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/mouse_card/mouse_card.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using vitrine::devices::M68705p3;
using vitrine::devices::MouseCard;

namespace {

// A program of ours: port A shows port B, the mouse's lines, and port C's line 3 follows its line 0. An interrupt is
// asked for while line 1 is low.
std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> rom(0x800, 0x9d);
  const std::vector<std::uint8_t> code{
      0xa6, 0xff, 0xb7, 0x04, //        LDA #$FF; STA $04    all of A is output
      0xa6, 0x40, 0xb7, 0x05, //        LDA #$40; STA $05    the interrupt
      0xa6, 0x08, 0xb7, 0x06, //        LDA #$08; STA $06
      0xb6, 0x01, 0xb7, 0x00, // loop:  LDA $01; STA $00
      0x16, 0x02,             //        BSET 3,$02
      0x00, 0x02, 0x02,       //        BRSET 0,$02,+2
      0x17, 0x02,             //        BCLR 3,$02
      0x1c, 0x01,             //        BSET 6,$01
      0x02, 0x02, 0x02,       //        BRSET 1,$02,+2
      0x1d, 0x01,             //        BCLR 6,$01
      0x20, 0xec,             //        BRA loop
  };
  std::ranges::copy(code, rom.begin() + 0x100);
  rom[0x784] = 0x40;
  rom[0x7fe] = 0x01;
  rom[0x7ff] = 0x00;
  return rom;
}
void run(MouseCard& card, int cycles) {
  for (int i = 0; i < cycles; ++i) {
    card.tick();
  }
}

} // namespace

TEST_CASE("The mouse card's microcontroller and the bus meet at the 6821", "[mouse_card]") {
  std::vector<std::uint8_t> rom(MouseCard::kRomSize);
  for (std::size_t i = 0; i < rom.size(); ++i) {
    rom[i] = static_cast<std::uint8_t>(i >> 8);
  }
  MouseCard card(rom, program());
  CHECK(card.rom(0x20) == 0);
  // Port B: the page and the four lines to the microcontroller, but its line 3 comes back.
  card.write_port(2, 0x7e);
  card.write_port(3, 0x04);
  card.write_port(1, 0x04);
  card.write_port(2, 0x3a);
  CHECK(card.rom(0x20) == 5);
  run(card, 400);
  CHECK((card.read_port(2) & 0x80) != 0);
  CHECK_FALSE(card.irq());
  card.write_port(2, 0x0a);
  run(card, 400);
  CHECK((card.read_port(2) & 0x80) == 0);
  CHECK(card.irq());
}

TEST_CASE("The mouse card's lines step with the mouse", "[mouse_card]") {
  MouseCard card({}, program());
  card.write_port(1, 0x04);
  run(card, 400);
  int last = card.read_port(0);
  CHECK((last & 0x80) != 0);
  card.move(5, -3);
  card.set_button(true);
  int across = 0, down = 0;
  for (int i = 0; i < 8000; ++i) {
    card.tick();
    const int now = card.read_port(0);
    across += ((now ^ last) >> 1) & 1;
    down += ((now ^ last) >> 3) & 1;
    last = now;
  }
  CHECK(across == 5);
  CHECK(down == 3);
  CHECK((last & 0x85) == 0x01); // the button down, to the right, up
}

TEST_CASE("The mouse card sees the bus's lowest line at a strobe", "[mouse_card]") {
  MouseCard card({}, program());
  card.write_port(3, 0x04);
  card.see_strobe(0x80);
  CHECK((card.read_port(2) & 1) == 1);
  card.see_strobe(0x01);
  CHECK((card.read_port(2) & 1) == 0);
}
