// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS3556 (devices/video/tms3556): the register and VRAM ports, the ports' DMA pointer rules,
// the text, bitmap and mixed modes, the borders and the frame lines, and savestates.

#include "devices/video/tms3556/tms3556.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using namespace vitrine::devices;

void write_reg(Tms3556& vdp, int reg, std::uint8_t value) {
  vdp.reg_w(static_cast<std::uint8_t>(reg));
  vdp.reg_w(value);
}

void write_vram(Tms3556& vdp, std::uint16_t address, std::initializer_list<std::uint8_t> bytes) {
  write_reg(vdp, 1, static_cast<std::uint8_t>(address));
  write_reg(vdp, 2, static_cast<std::uint8_t>(address >> 8));
  for (const auto byte : bytes) {
    vdp.vram_w(byte);
  }
}

// The address registers are loaded from COL/ROW plus a fixed offset (MAME's tms3556 register model).
void set_address_reg(Tms3556& vdp, int index, std::uint16_t value) {
  const int pointer = index + 8;
  const std::uint16_t raw = static_cast<std::uint16_t>(value - ((pointer >= 0x0b && pointer <= 0x0e) ? 2 : 1));
  write_reg(vdp, 1, static_cast<std::uint8_t>(raw));
  write_reg(vdp, 2, static_cast<std::uint8_t>(raw >> 8));
  vdp.reg_w(static_cast<std::uint8_t>(pointer));
  vdp.reg_w(0x00);
}

// Crosses one frame so the vblank point resets the background colour and name offset, and leaves the
// raster at line 0 of the next frame.
void prime_frame(Tms3556& vdp) {
  for (int i = 0; i < Tms3556::kLinesPerFramePal; ++i) {
    vdp.tick_line();
  }
}

std::uint32_t pixel(const Tms3556& vdp, int x, int y) {
  return vdp.pixels()[static_cast<std::size_t>(y) * Tms3556::kTotalWidth + static_cast<std::size_t>(x)];
}

} // namespace

TEST_CASE("TMS3556: the 3-bit RGB palette", "[tms3556]") {
  CHECK(Tms3556::colour(0) == 0xFF000000u);
  CHECK(Tms3556::colour(1) == 0xFFFF0000u);
  CHECK(Tms3556::colour(2) == 0xFF00FF00u);
  CHECK(Tms3556::colour(4) == 0xFF0000FFu);
  CHECK(Tms3556::colour(7) == 0xFFFFFFFFu);
  for (int i = 0; i < 8; ++i) {
    CHECK((Tms3556::colour(i) >> 24) == 0xFFu);
  }
}

TEST_CASE("TMS3556: register and VRAM ports, with the DMA pointer and wrap", "[tms3556]") {
  Tms3556 vdp;
  // A register through the pointer port.
  write_reg(vdp, 6, 0x42);
  CHECK(vdp.control_reg(6) == 0x42);
  CHECK(vdp.reg_r() == 0);

  // VRAM writes through COL/ROW and the write port.
  write_vram(vdp, 0x0100, {0xab, 0xcd, 0xef});
  CHECK(vdp.vram()[0x0100] == 0xab);
  CHECK(vdp.vram()[0x0101] == 0xcd);
  CHECK(vdp.vram()[0x0102] == 0xef);

  // Reads after the init pointer (P40) come back from the same COL/ROW address.
  CHECK(vdp.initptr_r() == 0xff);
  write_reg(vdp, 1, 0x00);
  write_reg(vdp, 2, 0x01);
  CHECK(vdp.vram_r() == 0xab);
  CHECK(vdp.vram_r() == 0xcd);

  // The VRAM pointer wraps at BAMTF back to BAMP (address registers 15 and 9).
  set_address_reg(vdp, 1, 0x0100); // BAMP (address register index 1, pointer 9)
  set_address_reg(vdp, 7, 0x0102); // BAMTF (address register index 7, pointer 15)
  write_vram(vdp, 0x0100, {0x11, 0x22});
  CHECK(vdp.vram()[0x0100] == 0x11);
  CHECK(vdp.vram()[0x0101] == 0x22);
  CHECK(vdp.vram()[0x0102] == 0xef);
  // Writing the second byte at 0x0101 reaches BAMTF after it and the next byte lands at BAMP.
  write_vram(vdp, 0x0101, {0x44, 0x55});
  CHECK(vdp.vram()[0x0101] == 0x44);
  CHECK(vdp.vram()[0x0100] == 0x55);

  // The address registers: BAPA is index 2 (pointer 0x0a) and BAGC0 is index 3 (pointer 0x0b).
  set_address_reg(vdp, 2, 0x0000);
  set_address_reg(vdp, 3, 0x1000);
  CHECK(vdp.address_reg(2) == 0x0000);
  CHECK(vdp.address_reg(3) == 0x1000);
}

TEST_CASE("TMS3556: text mode draws the 40x25 cells, the borders and advances rows", "[tms3556]") {
  Tms3556 vdp;
  vdp.power_on();
  write_reg(vdp, 4, 0x00); // CM1: 50 Hz, no BT2
  write_reg(vdp, 5, 0x00); // CM2
  write_reg(vdp, 6, 0x40); // CM3: text mode
  write_reg(vdp, 7, 0x80); // CM4: margin/background blue (4)
  set_address_reg(vdp, 2, 0x0000); // BAPA: name table at 0
  set_address_reg(vdp, 3, 0x1000); // BAGC0: pattern table 0 at 0x1000
  // The name table: 40 cells, white foreground (name_hi = $E0), character 0 except cell 0 = 'A' ($41).
  for (int cell = 0; cell < 40; ++cell) {
    write_vram(vdp, static_cast<std::uint16_t>(cell * 2), {0xe0, static_cast<std::uint8_t>(cell == 0 ? 0x41 : 0x00)});
  }
  // 'A' line 9 (the first scanline of a character row) has its leftmost pixel set.
  write_vram(vdp, 0x14c1, {0x80});

  prime_frame(vdp);
  CHECK(vdp.scanline() == 0);
  CHECK(vdp.bg_color() == 4);
  vdp.tick_line(); // line 0: top border
  CHECK(pixel(vdp, 0, 0) == Tms3556::colour(4));
  CHECK(pixel(vdp, 335, 0) == Tms3556::colour(4));
  vdp.tick_line(); // line 1: first active line
  CHECK(pixel(vdp, 0, 1) == Tms3556::colour(4));    // left border
  CHECK(pixel(vdp, 8, 1) == Tms3556::colour(7));    // 'A's first pixel
  CHECK(pixel(vdp, 9, 1) == Tms3556::colour(4));    // and the background
  CHECK(pixel(vdp, 16, 1) == Tms3556::colour(4));   // next cell, character 0 is blank
  CHECK(pixel(vdp, 327, 1) == Tms3556::colour(4));  // last active pixel
  CHECK(pixel(vdp, 335, 1) == Tms3556::colour(4));  // right border
  CHECK(vdp.char_line_counter() == 9);

  // Ten lines of a character row: the counter reaches 0 and the name offset moves to the next row.
  for (int line = 0; line < 9; ++line) {
    vdp.tick_line();
  }
  CHECK(vdp.char_line_counter() == 0);
  CHECK(vdp.name_offset() == 80);
  vdp.tick_line(); // line 11: the next row starts with line 9 of its characters again
  CHECK(vdp.char_line_counter() == 9);
  // The next row's cells are blank (character 0, pattern 0).
  CHECK(pixel(vdp, 8, 11) == Tms3556::colour(4));
}

TEST_CASE("TMS3556: bitmap mode draws three bitplanes and loads CM4 after each line", "[tms3556]") {
  Tms3556 vdp;
  vdp.power_on();
  write_reg(vdp, 6, 0x80); // CM3: bitmap mode
  write_reg(vdp, 7, 0x00); // CM4: background black
  set_address_reg(vdp, 2, 0x0000); // BAPA: bitmap table at 0
  // Cell 0's first pixel: blue bit only.
  write_vram(vdp, 0x0000, {0x80, 0x00, 0x00});
  // The trailing byte of line 1 is at 40 * 3 = 120.
  write_vram(vdp, 0x0078, {0x20}); // background red (1)
  // Line 2 starts at name offset 122 (120 pixels + trailing byte + 2) and its trailing byte is at 242.
  write_vram(vdp, 0x00f2, {0x40}); // background green (2)

  prime_frame(vdp);
  vdp.tick_line(); // line 0: top border
  vdp.tick_line(); // line 1: bitmap
  CHECK(pixel(vdp, 0, 1) == Tms3556::colour(0));
  CHECK(pixel(vdp, 8, 1) == Tms3556::colour(4)); // first pixel is blue
  CHECK(pixel(vdp, 9, 1) == Tms3556::colour(0));
  CHECK(pixel(vdp, 335, 1) == Tms3556::colour(0)); // right border still the old background
  CHECK(vdp.bg_color() == 1);
  vdp.tick_line(); // line 2: its left/right border uses the background loaded after line 1
  CHECK(pixel(vdp, 0, 2) == Tms3556::colour(1));
  CHECK(pixel(vdp, 8, 2) == Tms3556::colour(0));
  CHECK(vdp.bg_color() == 2);
}

TEST_CASE("TMS3556: mixed mode switches from text to bitmap on the trailing byte", "[tms3556]") {
  Tms3556 vdp;
  vdp.power_on();
  write_reg(vdp, 6, 0xc0); // CM3: mixed mode
  write_reg(vdp, 7, 0x00); // CM4: margin black, BG0 black
  set_address_reg(vdp, 2, 0x0000);
  set_address_reg(vdp, 3, 0x0000);
  // Text row 0: all zeros, 10 lines; the trailing byte at 80 asks for a bitmap line next.
  write_vram(vdp, 0x0050, {0x10});
  // The bitmap line's first pixel is blue, laid at name offset 82; its trailing byte at 202 is yellow's
  // background code ($60: bits 5-7 = 3).
  write_vram(vdp, 0x0052, {0x80, 0x00, 0x00});
  write_vram(vdp, 0x00ca, {0x60});

  prime_frame(vdp);
  for (int line = 0; line < 11; ++line) { // line 0 border, lines 1-10 text row 0
    vdp.tick_line();
  }
  CHECK(vdp.bg_color() == 0);
  vdp.tick_line(); // line 11: the bitmap line
  CHECK(pixel(vdp, 8, 11) == Tms3556::colour(4));
  CHECK(vdp.bg_color() == 3);
}

TEST_CASE("TMS3556: 50/60 Hz frame lengths, mode off and savestates", "[tms3556]") {
  SECTION("PAL 313 lines, NTSC 262 lines") {
    Tms3556 vdp;
    CHECK(vdp.lines_per_frame() == 313);
    CHECK(vdp.active_height() == 250);
    for (int i = 0; i < 312; ++i) {
      vdp.tick_line();
    }
    CHECK(vdp.scanline() == 312);
    vdp.tick_line();
    CHECK(vdp.scanline() == 0);
    write_reg(vdp, 4, 0x40); // CM1 bit 6: BT2, 525 lines / 60 Hz
    CHECK(vdp.lines_per_frame() == 262);
    CHECK(vdp.active_height() == 210);
    for (int i = 0; i < 261; ++i) {
      vdp.tick_line();
    }
    CHECK(vdp.scanline() == 261);
    vdp.tick_line();
    CHECK(vdp.scanline() == 0);
  }
  SECTION("mode off fills the active lines with the background") {
    Tms3556 vdp;
    write_reg(vdp, 6, 0x00);
    write_reg(vdp, 7, 0x80);
    prime_frame(vdp);
    vdp.tick_line();
    vdp.tick_line();
    CHECK(pixel(vdp, 100, 1) == Tms3556::colour(4));
  }
  SECTION("state round-trips") {
    Tms3556 vdp;
    write_reg(vdp, 6, 0x40);
    write_reg(vdp, 7, 0x80);
    set_address_reg(vdp, 2, 0x0000);
    set_address_reg(vdp, 3, 0x1000);
    write_vram(vdp, 0x0010, {0x12, 0x34, 0x56});
    prime_frame(vdp);
    for (int i = 0; i < 5; ++i) {
      vdp.tick_line();
    }
    std::vector<std::byte> bytes;
    {
      auto writer = vitrine::emu::StateArchive::writer(bytes);
      vdp.sync_state(writer);
    }
    const auto scanline = vdp.scanline();
    const auto reg6 = vdp.control_reg(6);
    const auto table = vdp.vram()[0x10];
    for (int i = 0; i < 7; ++i) {
      vdp.tick_line();
    }
    write_reg(vdp, 6, 0x00);
    {
      auto reader = vitrine::emu::StateArchive::reader(bytes);
      vdp.sync_state(reader);
      reader.finish();
    }
    CHECK(vdp.scanline() == scanline);
    CHECK(vdp.control_reg(6) == reg6);
    CHECK(vdp.vram()[0x10] == table);
    CHECK(vdp.address_reg(3) == 0x1000);
  }
}

TEST_CASE("TMS3556: reset clears the control state and power-on clears VRAM", "[tms3556]") {
  Tms3556 vdp;
  write_reg(vdp, 6, 0x40);
  write_vram(vdp, 0x1234, {0x5a});

  vdp.reset();
  CHECK(vdp.control_reg(6) == 0x00);
  CHECK(vdp.address_reg(0) == 0xffff);
  CHECK(vdp.scanline() == 0);
  CHECK(vdp.vram()[0x1234] == 0x5a);
  CHECK(vdp.name_offset() == 0);

  vdp.power_on();
  CHECK(vdp.control_reg(6) == 0x00);
  CHECK(vdp.vram()[0x1234] == 0x00);
  CHECK(vdp.bg_color() == 0);
}

TEST_CASE("TMS3556: generator address registers use their two-byte offsets", "[tms3556]") {
  Tms3556 vdp;

  set_address_reg(vdp, 2, 0x0000); // BAPA uses COL/ROW plus 1.
  set_address_reg(vdp, 3, 0x1000); // BAGC0: special pointer 11 uses COL/ROW plus 2.
  set_address_reg(vdp, 6, 0x2000); // BAGC3: pointer 14 also uses plus 2.
  set_address_reg(vdp, 7, 0x3000); // BAMTF uses COL/ROW plus 1.

  // The low address is $1000 for BAGC0 and $2000 for BAGC3.
  CHECK(vdp.address_reg(2) == 0x0000);
  CHECK(vdp.address_reg(3) == 0x1000);
  CHECK(vdp.address_reg(6) == 0x2000);
  CHECK(vdp.address_reg(7) == 0x3000);
}

TEST_CASE("TMS3556: read DMA wraps from BAMTF back to BAMP", "[tms3556]") {
  Tms3556 vdp;
  set_address_reg(vdp, 1, 0x0100); // BAMP
  set_address_reg(vdp, 7, 0x0102); // BAMTF
  write_vram(vdp, 0x0100, {0x11, 0x22});

  // P40 makes the first read use the COL/ROW address exactly.
  CHECK(vdp.initptr_r() == 0xff);
  write_reg(vdp, 1, 0x00);
  write_reg(vdp, 2, 0x01);
  CHECK(vdp.vram_r() == 0x11);
  CHECK(vdp.vram_r() == 0x22);
  CHECK(vdp.vram_r() == 0x11); // $0102 wraps to BAMP $0100.
  CHECK(vdp.vram()[0x0100] == 0x11);
  CHECK(vdp.vram()[0x0101] == 0x22);
}

TEST_CASE("TMS3556: a save in a text row continues identically in a second chip", "[tms3556]") {
  Tms3556 first;
  write_reg(first, 6, 0x40);
  write_reg(first, 7, 0x80);
  set_address_reg(first, 2, 0x0000);
  set_address_reg(first, 3, 0x1000);
  for (int cell = 0; cell < 40; ++cell) {
    write_vram(first, static_cast<std::uint16_t>(cell * 2), {0xe0, 0x00});
  }
  write_vram(first, 0x14c1, {0x80});

  prime_frame(first);
  first.tick_line();
  first.tick_line(); // scanline 1: row 0 has one character line left to draw.
  CHECK(first.scanline() == 2);
  CHECK(first.char_line_counter() == 9);

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    first.sync_state(writer);
  }

  Tms3556 second;
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    second.sync_state(reader);
    reader.finish();
  }

  for (int i = 0; i < 9; ++i) {
    first.tick_line();
    second.tick_line();
  }

  CHECK(second.scanline() == first.scanline());
  CHECK(second.char_line_counter() == first.char_line_counter());
  CHECK(second.name_offset() == first.name_offset());
  CHECK(second.char_line_counter() == 0);
  CHECK(second.name_offset() == 80);
  CHECK(pixel(second, 8, 10) == pixel(first, 8, 10));
  CHECK(pixel(second, 16, 10) == pixel(first, 16, 10));
}
