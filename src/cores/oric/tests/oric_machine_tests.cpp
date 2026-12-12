// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Oric's machine on its own, with a ROM of its own (no firmware needed): the ULA's picture from the RAM's
// attributes, the keyboard matrix, the AY's bus on the VIA, the joystick interfaces.

#include "cores/oric/keyboard.h"
#include "cores/oric/machine.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string_view>
#include <utility>

namespace {

using namespace vitrine::cores::oric;

// A ROM that does nothing: SEI, then JMP to itself.
std::vector<std::uint8_t> idle_rom() {
  std::vector<std::uint8_t> rom(0x4000, 0xEA);
  rom[0] = 0x78;  // SEI
  rom[1] = 0x4C;  // JMP &C001
  rom[2] = 0x01;
  rom[3] = 0xC0;
  for (const int v : {0x3FFA, 0x3FFC, 0x3FFE}) {
    rom[static_cast<std::size_t>(v)] = 0x00;
    rom[static_cast<std::size_t>(v + 1)] = 0xC0;
  }
  return rom;
}

std::unique_ptr<Machine> machine(Joystick joystick = Joystick::None) {
  Config c;
  c.rom = idle_rom();
  c.joystick = joystick;
  auto m = std::make_unique<Machine>(std::move(c));
  m->monitor_on = false;
  return m;
}

int code_of(std::string_view control) {
  for (const auto& k : keys()) {
    if (control == k.control) {
      return k.code;
    }
  }
  return -1;
}

// the pixel the ULA put out at a picture line and column (each column six pixels, from H 1)
std::uint8_t pixel(const Machine& m, int line, int column, int px) {
  return m.raw_picture[static_cast<std::size_t>(line) * Ula::kLinePixels + static_cast<std::size_t>((column + 1) * 6 + px)];
}

// a frame with the screen as left: text mode, the character set as it lies in RAM
void frame(Machine& m) { m.execute_frame(true); }

void clear_screen(Machine& m) {
  for (int a = 0xBB80; a < 0xBB80 + 28 * 40; ++a) {
    m.ram[static_cast<std::size_t>(a)] = 0x20;  // spaces
  }
  for (int a = 0xB400; a < 0xBC00; ++a) {
    if (a < 0xBB80) {
      m.ram[static_cast<std::size_t>(a)] = 0;  // blank character sets
    }
  }
  m.ram[0xBFDF] = 0x1A;  // (the mode: 50 Hz text, from the last cell)
}

} // namespace

TEST_CASE("Oric ULA: serial attributes take effect from their own cell, and the line starts afresh", "[oric]") {
  auto m = machine();
  clear_screen(*m);
  frame(*m);
  // row 0: red paper (&11) in column 2, green ink (&02) in column 4, and a solid character (all 6 bits) in 5
  m->ram[0xBB80 + 2] = 0x11;
  m->ram[0xBB80 + 4] = 0x02;
  m->ram[0xBB80 + 5] = 0x7F;
  for (int r = 0; r < 8; ++r) {
    m->ram[static_cast<std::size_t>(0xB400 + 0x7F * 8 + r)] = 0x3F;
  }
  // row 1: the same solid character, inverted (bit 7), on the default colours
  m->ram[0xBB80 + 40 + 3] = 0xFF;
  frame(*m);
  CHECK(pixel(*m, 0, 0, 0) == 0);  // black paper
  CHECK(pixel(*m, 0, 1, 5) == 0);
  CHECK(pixel(*m, 0, 2, 0) == 1);  // the attribute's own cell, in its new paper
  CHECK(pixel(*m, 0, 3, 3) == 1);
  CHECK(pixel(*m, 0, 4, 0) == 1);  // the ink attribute's cell: paper
  CHECK(pixel(*m, 0, 5, 0) == 2);  // the solid character: green ink
  CHECK(pixel(*m, 7, 39, 5) == 1);  // red paper to the end of the line
  CHECK(pixel(*m, 8, 2, 0) == 0);   // the next line starts black on white again
  CHECK(pixel(*m, 8, 3, 0) == 0);   // the inverted solid character: white ink, inverted, is black...
  CHECK(pixel(*m, 8, 4, 0) == 0);   // ...and the paper around it black
  // the borders and the blanked lines are black (8)
  CHECK(m->raw_picture[0] == 8);
  CHECK(m->raw_picture[static_cast<std::size_t>(230) * Ula::kLinePixels + 100] == 8);
}

TEST_CASE("Oric ULA: double height, blinking and HIRES with its three text rows", "[oric]") {
  auto m = machine();
  clear_screen(*m);
  // a character whose rows are distinct: row r has bit (5 - (r % 6)) set
  for (int r = 0; r < 8; ++r) {
    m->ram[static_cast<std::size_t>(0xB400 + 'A' * 8 + r)] = static_cast<std::uint8_t>(0x20 >> (r % 6));
  }
  // row 2: double height (&0A) then A; row 3: the same (its lower half)
  m->ram[0xBB80 + 2 * 40] = 0x0A;
  m->ram[0xBB80 + 2 * 40 + 1] = 'A';
  m->ram[0xBB80 + 3 * 40] = 0x0A;
  m->ram[0xBB80 + 3 * 40 + 1] = 'A';
  frame(*m);
  // text row 2 is lines 16-23: double height shows character rows (line / 2) & 7 = 0,0,1,1,2,2,3,3
  CHECK(pixel(*m, 16, 1, 0) == 7);  // row 0: bit 5, the first pixel
  CHECK(pixel(*m, 17, 1, 0) == 7);
  CHECK(pixel(*m, 18, 1, 1) == 7);  // row 1: bit 4
  CHECK(pixel(*m, 23, 1, 3) == 7);  // row 3
  CHECK(pixel(*m, 24, 1, 4) == 7);  // text row 3, line 24: (24 / 2) & 7 = 4
  // blink (&0C): the character shows for 16 fields and not for the next 16
  m->ram[0xBB80 + 2 * 40] = 0x0C;
  m->ram[0xBB80 + 2 * 40 + 1] = 0x7F;
  for (int r = 0; r < 8; ++r) {
    m->ram[static_cast<std::size_t>(0xB400 + 0x7F * 8 + r)] = 0x3F;
  }
  int on = 0, off = 0;
  for (int f = 0; f < 32; ++f) {
    frame(*m);
    (pixel(*m, 16, 1, 0) == 7 ? on : off) += 1;
  }
  CHECK(on == 16);
  CHECK(off == 16);
  // HIRES (&1E, 50 Hz) in the last cell of the screen takes the next field from A000; lines 200-223 stay text
  m->ram[0xBB80 + 2 * 40] = 0x20;
  for (int a = 0xA000; a < 0xA000 + 200 * 40; ++a) {
    m->ram[static_cast<std::size_t>(a)] = 0x40;  // empty pixels (bit 6: not an attribute)
  }
  m->ram[0xA000 + 10 * 40 + 7] = 0x7F;  // line 10, column 7: six ink pixels
  m->ram[0xBFDF] = 0x1E;
  frame(*m);  // (the attribute at the end of this field)
  frame(*m);
  CHECK(pixel(*m, 10, 7, 0) == 7);
  CHECK(pixel(*m, 10, 6, 0) == 0);
  // the text rows below, from BF68 and the HIRES character set at 9800
  m->ram[0xBF68 + 3] = 'A';
  for (int r = 0; r < 8; ++r) {
    m->ram[static_cast<std::size_t>(0x9800 + 'A' * 8 + r)] = 0x3F;
  }
  frame(*m);
  CHECK(pixel(*m, 200, 3, 2) == 7);
}

TEST_CASE("Oric ULA: 60 Hz fields are 264 lines, 50 Hz 312", "[oric]") {
  auto m = machine();
  clear_screen(*m);
  frame(*m);
  frame(*m);
  CHECK(m->last_frame_cycles() == 312 * 64);
  m->ram[0xBFDF] = 0x18;  // text, 60 Hz
  frame(*m);
  frame(*m);
  CHECK(m->last_frame_cycles() == 264 * 64);
}

TEST_CASE("Oric: the keyboard matrix through the VIA's port B and the AY's port A", "[oric]") {
  auto m = machine();
  frame(*m);
  m->set_key(code_of("Key A"), true);  // row 6, column 5
  m->ay.select_register(7);
  m->ay.write(0x40);  // port A an output
  m->ay.select_register(14);
  m->ay.write(static_cast<std::uint8_t>(~(1 << 5)));  // column 5 selected (low)
  m->write(0x0302, 0xF7);                             // DDRB: PB3 the input
  m->write(0x0300, 0x06);                             // row 6
  frame(*m);
  CHECK((m->read(0x0300) & 0x08) != 0);
  m->write(0x0300, 0x05);  // another row
  frame(*m);
  CHECK((m->read(0x0300) & 0x08) == 0);
  m->write(0x0300, 0x06);
  m->ay.select_register(14);
  m->ay.write(0xFF);  // no column
  frame(*m);
  CHECK((m->read(0x0300) & 0x08) == 0);
}

TEST_CASE("Oric: the AY is written through the VIA (BC1 on CA2, BDIR on CB2)", "[oric]") {
  auto m = machine();
  frame(*m);
  m->write(0x0303, 0xFF);  // DDRA: all out
  // as the ROM does: the register's number with BDIR and BC1 high, then the value with BDIR alone
  // (a frame between each: the VIA's CA2 and CB2 follow the PCR at its next clock)
  for (const auto& [reg, value] : {std::pair{0x0301, 0x08}, std::pair{0x030C, 0xFF},  // latch the address: both high
                                   std::pair{0x030C, 0xDD}, std::pair{0x0301, 0x0C},  // inactive: both low
                                   std::pair{0x030C, 0xFD}, std::pair{0x030C, 0xDD}}) {  // write: CB2 alone high
    m->write(static_cast<std::uint16_t>(reg), static_cast<std::uint8_t>(value));
    frame(*m);
  }
  CHECK(m->ay.registers()[8] == 0x0C);
}

TEST_CASE("Oric: the IJK and PASE joystick interfaces on port A", "[oric]") {
  {
    auto m = machine(Joystick::Ijk);
    m->write(0x0302, 0xFF);  // DDRB: PB4 (the printer's strobe) an output...
    m->write(0x0300, 0x00);  // ...low: the IJK answers
    m->write(0x0303, 0xC0);  // PA6 and PA7 out
    m->write(0x0301, 0x40);  // PA6: the left stick
    m->joystick[0] = 0x08;   // right
    frame(*m);
    CHECK((m->read(0x030F) & 0x3F) == 0x1E);  // PA5 low (it is there), PA0 low (right)
    m->joystick[0] = 0;
    frame(*m);
    CHECK((m->read(0x030F) & 0x3F) == 0x1F);
    m->write(0x0300, 0x10);  // strobe high: nothing
    m->joystick[0] = 0x10;
    frame(*m);
    CHECK((m->read(0x030F) & 0x3F) == 0x3F);
  }
  {
    auto m = machine(Joystick::Pase);
    m->write(0x0303, 0xC0);
    m->write(0x0301, 0x80);  // PA7: stick 1
    m->joystick[0] = 0x10 | 0x01;  // fire and up
    frame(*m);
    CHECK((m->read(0x030F) & 0x3F) == (0x3F & ~0x20 & ~0x10));
  }
}
