// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/v9938/v9938.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::V9938;

namespace {

// The first pixel of the display on output row 50 (line 25: inside the display at either height).
constexpr int kRow50 = 50 * V9938::kWidth + 26;

// A V9958 driven through its ports as a CPU would, at dot `dot`. It starts in Graphic 4 (R0 = 6) with a command
// of NX 2 and NY 1 and the colour 10 in R44.
struct Rig {
  V9938 chip{V9938::Model::V9958, false};
  int dot = 0;

  void write_register(int r, int value) {
    chip.write_control(static_cast<std::uint8_t>(value), dot);
    chip.write_control(static_cast<std::uint8_t>(0x80 | r), dot);
  }
  int read_status(int s) {
    write_register(15, s);
    return chip.read_status(dot);
  }
  // R46 written, and the chip run long enough for a two-pixel command to finish.
  void run_command(int command) {
    write_register(46, command);
    chip.run_to(dot += 400);
  }

  Rig() {
    write_register(0, 6);   // Graphic 4
    write_register(40, 2);  // NX
    write_register(42, 1);  // NY
    write_register(44, 10); // CLR
  }
};

} // namespace

// Each command once, on VRAM byte 0 holding pixels 3 and 4 and the destination at x = 4 (byte 2).
TEST_CASE("V9938 command transfers and drawing", "[v9938]") {
  Rig rig;
  auto& vram = rig.chip.vram();
  vram[0] = 0x34;
  rig.write_register(36, 4); // DX
  SECTION("POINT") {
    rig.run_command(0x40);
    CHECK(rig.read_status(7) == 3);
  }
  SECTION("PSET") {
    rig.run_command(0x50);
    CHECK(vram[2] == 0xA0);
  }
  SECTION("SRCH") {
    rig.write_register(44, 4);
    rig.run_command(0x60);
    CHECK((rig.read_status(2) & 0x10) != 0); // BD: found
    CHECK(rig.read_status(8) == 1);
  }
  SECTION("LINE") {
    rig.run_command(0x70);
    CHECK(vram[2] == 0xA0);
    CHECK(vram[130] == 10);
    CHECK(vram[131] == 0xA0);
  }
  SECTION("LMMV") {
    rig.run_command(0x80);
    CHECK(vram[2] == 0xAA);
  }
  SECTION("LMMM") {
    rig.run_command(0x90);
    CHECK(vram[2] == 0x34);
  }
  SECTION("LMCM: each pixel waits for S7 to be read") {
    rig.run_command(0xA0);
    CHECK(rig.read_status(7) == 3);
    rig.dot += 100;
    CHECK(rig.read_status(7) == 4);
  }
  SECTION("LMMC: each pixel waits for R44") {
    rig.run_command(0xB0);
    CHECK((rig.read_status(2) & 0x81) == 0x81); // TR and CE
    rig.write_register(44, 1);
    rig.dot += 100;
    CHECK((rig.read_status(2) & 0x01) == 0);
    CHECK(vram[2] == 0xA1);
  }
  SECTION("HMMV") {
    rig.run_command(0xC0);
    CHECK(vram[2] == 10);
  }
  SECTION("HMMM") {
    rig.run_command(0xD0);
    CHECK(vram[2] == 0x34);
  }
  SECTION("YMMM: runs to the edge of the screen") {
    rig.write_register(38, 1); // DY
    rig.write_register(36, 0);
    rig.write_register(46, 0xE0);
    CHECK((rig.read_status(2) & 0x01) != 0);
    rig.dot += 5000;
    CHECK((rig.read_status(2) & 0x01) == 0);
    CHECK(vram[128] == 0x34);
  }
  SECTION("HMMC") {
    rig.run_command(0xF0);
    CHECK(vram[2] == 10);
  }
}

// PSET with IMP, AND, OR, EOR and NOT on a pixel of 12, then the T versions with a source of 0 (no change).
TEST_CASE("V9938 logical operations and transparency", "[v9938]") {
  Rig rig;
  constexpr int kExpected[] = {10, 8, 14, 6, 5};
  for (int op = 0; op < 5; ++op) {
    CAPTURE(op);
    auto& byte = rig.chip.vram()[0];
    byte = 0xC7;
    rig.write_register(44, 10);
    rig.run_command(0x50 + op);
    CHECK(byte == 16 * kExpected[op] + 7);
    rig.write_register(44, 0);
    rig.run_command(0x58 + op);
    CHECK(byte == 16 * kExpected[op] + 7);
  }
}

// PSET of colour 255 in each bitmap mode (the bits a pixel holds), the line interrupt at R19 = 0 with IE1 on,
// and the pixel shown.
TEST_CASE("V9938 bitmap modes and line interrupt", "[v9938]") {
  for (const int mode : {6, 8, 10, 14}) {
    CAPTURE(mode);
    Rig rig;
    rig.write_register(0, mode | 0x10); // the mode, IE1
    rig.write_register(1, 0x40);        // BL
    rig.write_register(2, 31);
    rig.write_register(44, 255);
    rig.run_command(0x50);
    CHECK(rig.chip.vram()[0] == (mode == 8 ? 0xC0 : mode == 14 ? 0xFF : 0xF0));
    rig.chip.run_to(rig.dot = V9938::kLineDots * 26);
    CHECK(rig.chip.interrupt());
    CHECK((rig.read_status(1) & 0x01) != 0); // FH, cleared by the read
    CHECK_FALSE(rig.chip.interrupt());
    CHECK(rig.chip.pixels()[kRow50] == (mode == 8 ? 0xFF6DFF6Du : 0xFFFFFFFFu));
  }
}

TEST_CASE("V9938 line interrupt below the picture", "[v9938]") {
  constexpr int kLine = 224; // the picture has 192
  constexpr int kTopBorder = 24;
  Rig rig;
  rig.write_register(0, 6 | 0x10); // IE1
  rig.write_register(19, kLine);
  rig.chip.run_to(rig.dot = V9938::kLineDots * (kTopBorder + kLine));
  CHECK_FALSE(rig.chip.interrupt());
  rig.chip.run_to(rig.dot += V9938::kLineDots * 2);
  CHECK(rig.chip.interrupt());
}

TEST_CASE("V9938 ports, read-ahead and VRAM bank carry", "[v9938]") {
  Rig rig;
  // a write across the 64K boundary: R14 counts on
  rig.write_register(14, 3);
  rig.chip.write_control(0xFF, 0);
  rig.chip.write_control(0x7F, 0);
  rig.chip.write_data(0x23, 0);
  rig.chip.write_data(0x45, 0);
  CHECK(rig.chip.vram()[0xFFFF] == 0x23);
  CHECK(rig.chip.vram()[0x10000] == 0x45);
  // and read back, the read address reading ahead
  rig.write_register(14, 3);
  rig.chip.write_control(0xFF, 0);
  rig.chip.write_control(0x3F, 0);
  CHECK(rig.chip.read_data(0) == 0x23);
  CHECK(rig.chip.read_data(0) == 0x45);
  // indirect writes through R17, which counts on
  rig.write_register(17, 23);
  rig.chip.write_indirect(55, 0);
  CHECK(rig.chip.reg(23) == 55);
  CHECK(rig.chip.reg(17) == 24);
  // the V9958's WTE holds the next access back
  rig.write_register(25, 0x04);
  rig.chip.write_data(0, 100);
  CHECK(rig.chip.port_ready() > 100);
  // and its CMD runs a command outside the bitmap modes, in Graphic 7's coordinates (one byte a pixel, the odd
  // pixels in the second bank)
  rig.write_register(25, 0x40);
  rig.write_register(0, 0);
  rig.write_register(36, 1);
  rig.run_command(0x50);
  CHECK(rig.chip.vram()[0x10000] == 10);
}

// Character 0's top-left pixel set, colour 15 made red, in each pattern mode.
TEST_CASE("V9938 tile modes, text blink and programmable palette", "[v9938]") {
  Rig rig;
  auto& vram = rig.chip.vram();
  rig.write_register(8, 0x02); // SPD: no sprites
  rig.write_register(1, 0x40);
  rig.write_register(2, 8);
  rig.write_register(3, 0x40);
  rig.write_register(4, 0);
  rig.write_register(16, 15);
  rig.chip.write_palette(0x70, 0);
  rig.chip.write_palette(0, 0);
  vram[0] = 0x80;
  vram[4096] = 0xF0;
  int x = 0;
  SECTION("Graphic 1") { rig.write_register(0, 0); }
  SECTION("Graphic 2") {
    rig.write_register(0, 2);
    rig.write_register(3, 0xFF);
    vram[8192] = 0xF0;
    rig.write_register(2, 12);
  }
  SECTION("Graphic 3") {
    rig.write_register(0, 4);
    rig.write_register(3, 0xFF);
    vram[8192] = 0xF0;
    rig.write_register(2, 12);
  }
  SECTION("Multicolour") {
    rig.write_register(0, 0);
    rig.write_register(1, 0x48);
    vram[0] = 0xF0;
  }
  SECTION("Text 1") {
    rig.write_register(0, 0);
    rig.write_register(1, 0x50);
    rig.write_register(7, 0xF0);
    x = 16;
  }
  SECTION("Text 2 blink: the alternate colours (R12) in the alternate phase") {
    rig.write_register(0, 4);
    rig.write_register(1, 0x50);
    rig.write_register(12, 0xF0);
    rig.write_register(13, 0x10);
    vram[4096] = 0x80;
    x = 16;
    rig.chip.run_to(rig.dot = static_cast<int>(rig.chip.frame_dots()));
  }
  rig.chip.run_to(rig.dot + V9938::kLineDots * 26);
  CHECK(rig.chip.pixels()[kRow50 + x] == 0xFFFF0000u);
}

// Nine sprites on line 0 in Graphic 3, the second ORed onto the first (CC): the ninth is flagged, the colours OR.
TEST_CASE("V9938 sprite mode 2 line colours, EC CC IC and ninth sprite", "[v9938]") {
  Rig rig;
  rig.write_register(1, 0x40);
  rig.write_register(5, 0x7C);
  rig.write_register(6, 4);
  auto& vram = rig.chip.vram();
  vram[8192] = 0xC0;
  for (int i = 0; i < 9; ++i) {
    vram[0x3E00 + 4 * i] = 255;   // Y
    vram[0x3E01 + 4 * i] = 32;    // X
    vram[0x3C00 + 16 * i] = 0xA2; // EC, IC, colour 2
  }
  vram[0x3C10] = 0xCD; // the second: EC, CC, colour 13
  rig.chip.run_to(rig.dot = 26 * V9938::kLineDots);
  CHECK(rig.chip.pixels()[kRow50] == 0xFFFFFFFFu);
  CHECK(rig.read_status(0) == 0x48);
}

TEST_CASE("V9958 YJK, YAE, left mask and two-page scroll", "[v9938][v9958]") {
  Rig rig;
  rig.write_register(1, 0x40);
  rig.write_register(8, 0x02);
  rig.write_register(0, 14); // Graphic 7
  rig.write_register(2, 31);
  auto& vram = rig.chip.vram();
  std::uint32_t expected = 0xFFFFFFFFu;
  SECTION("YJK with no chroma is grey: Y 31 white") {
    rig.write_register(25, 0x08);
    vram[0] = 248;
  }
  SECTION("YAE: A set takes a colour register") {
    rig.write_register(25, 0x18);
    vram[0] = 0xF8;
    rig.write_register(16, 15);
    rig.chip.write_palette(7, 0);
    rig.chip.write_palette(0, 0);
    expected = 0xFF0000FFu;
  }
  SECTION("MSK hides the left 8 dots") {
    rig.write_register(25, 0x02);
    vram[0] = 255;
    expected = 0xFF000000u;
  }
  SECTION("SP2 with a fine scroll reaches the second page") {
    rig.write_register(0, 6);
    rig.write_register(2, 63);
    rig.write_register(25, 0x01);
    rig.write_register(26, 33);
    rig.write_register(27, 7);
    vram[32768] = 15;
  }
  rig.chip.run_to(V9938::kLineDots * 26);
  CHECK(rig.chip.pixels()[kRow50] == expected);
}

// HMMV of 200 bytes takes time; a state saved part way through finishes the same.
TEST_CASE("V9938 command timing and midway replay", "[v9938]") {
  Rig rig;
  rig.write_register(40, 200);
  rig.write_register(46, 0xC0);
  rig.chip.run_to(V9938::kLineDots);
  CHECK(rig.chip.vram()[30] == 10);
  CHECK(rig.chip.vram()[31] == 0);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  rig.chip.sync_state(writer);
  rig.chip.run_to(1300);
  CHECK(rig.chip.vram()[99] == 10);
  auto reader = vitrine::emu::StateArchive::reader(state);
  rig.chip.sync_state(reader);
  CHECK(rig.chip.vram()[99] == 0);
  rig.chip.run_to(1300);
  CHECK(rig.chip.vram()[99] == 10);
}

// Interlace with EO: the two fields show the two pages, one in each output row; R23 scrolls a line.
TEST_CASE("V9938 scroll, interlaced fields and vblank acknowledgement", "[v9938]") {
  Rig rig;
  rig.write_register(1, 0x60); // BL, IE0
  rig.write_register(2, 63);
  rig.write_register(8, 0x02);
  rig.write_register(9, 0x0C); // IL, EO
  rig.write_register(23, 1);
  auto& vram = rig.chip.vram();
  vram[128] = 0xF0;
  vram[32768 + 128] = 0x20;
  rig.dot = static_cast<int>(rig.chip.frame_dots());
  rig.chip.run_to(rig.dot);
  REQUIRE(rig.chip.interrupt());
  CHECK((rig.read_status(0) & 0x80) != 0);
  CHECK_FALSE(rig.chip.interrupt());
  CHECK((rig.read_status(2) & 0x02) != 0);
  rig.chip.run_to(2 * rig.dot);
  CHECK(rig.chip.pixels()[kRow50] == 0xFFFFFFFFu);
  CHECK(rig.chip.pixels()[kRow50 + V9938::kWidth] == 0xFF24DA24u);
}

// The 64K of expansion RAM: MXC points the port at it, MXD and MXS the commands; the VRAM keeps what it has, and without
// the RAM fitted the bits do nothing.
TEST_CASE("V9938 expansion RAM through the port and the commands", "[v9938]") {
  for (const bool fitted : {true, false}) {
    INFO(fitted);
    V9938 chip(V9938::Model::V9938, true, 128, fitted);
    CHECK(chip.expansion().size() == (fitted ? 0x10000u : 0u));
    int dot = 0;
    const auto write_register = [&](int r, int value) {
      chip.write_control(static_cast<std::uint8_t>(value), dot);
      chip.write_control(static_cast<std::uint8_t>(0x80 | r), dot);
    };
    write_register(0, 6);     // Graphic 4
    write_register(45, 0x40); // MXC
    chip.write_control(0x00, dot);
    chip.write_control(0x40, dot); // write from address 0
    chip.write_data(0x5A, dot);
    CHECK(chip.vram()[0] == (fitted ? 0x00 : 0x5A));
    // HMMM: the byte at (0, 0) of the expansion RAM to (4, 0) of the VRAM
    write_register(36, 4);    // DX
    write_register(40, 2);    // NX
    write_register(42, 1);    // NY
    write_register(45, 0x10); // MXS
    write_register(46, 0xD0);
    chip.run_to(dot += 400);
    CHECK(chip.vram()[2] == 0x5A);
    // PSET with MXD
    write_register(36, 0);
    write_register(38, 0); // DY, which HMMM left a row on
    write_register(44, 0x0C);
    write_register(45, 0x20);
    write_register(46, 0x50);
    CHECK((fitted ? chip.expansion()[0] : chip.vram()[0]) == 0xCA);
  }
}

TEST_CASE("V9938 mouse counts and switches", "[v9938]") {
  Rig rig;
  rig.chip.move_mouse(5, 5); // not in the mouse mode: nobody counts
  rig.write_register(8, 0x80);
  CHECK(rig.read_status(3) == 0);
  rig.chip.move_mouse(100, -3);
  rig.chip.move_mouse(100, -4);
  rig.chip.set_mouse_switches(true, false);
  CHECK(rig.read_status(3) == 127); // it stops at its most
  CHECK(rig.read_status(3) == 0);
  CHECK(rig.read_status(5) == 0xF9);
  CHECK(rig.read_status(5) == 0);
  CHECK((rig.read_status(1) & 0xC0) == 0x40);
  rig.chip.set_mouse_switches(false, true);
  CHECK((rig.read_status(1) & 0xC0) == 0x80);
  rig.write_register(8, 0);
  CHECK((rig.read_status(1) & 0xC0) == 0);
}

// /RESET restores the V9958's power-on registers and status, but leaves VRAM changed.
TEST_CASE("V9938 reset restores control and status state", "[v9938]") {
  V9938 chip(V9938::Model::V9958, false);
  chip.vram()[0] = 0xA5;
  chip.write_control(0x32, 0);
  chip.write_control(0xA0, 0);
  chip.write_control(0xD6, 0);
  chip.write_control(0xB5, 0);
  chip.reset();

  CHECK(chip.vram()[0] == 0xA5);
  CHECK(chip.reg(0) == 0);
  CHECK(chip.reg(1) == 0);
  CHECK(chip.reg(14) == 0);
  CHECK(chip.status() == 0x1F);
  chip.write_control(0x00, 0);
  chip.write_control(0x8F, 0);
  CHECK(chip.read_status(0) == 0x1F);
  chip.write_control(0x01, 0);
  chip.write_control(0x8F, 0);
  CHECK(chip.read_status(0) == 0x04);
  chip.write_control(0x02, 0);
  chip.write_control(0x8F, 0);
  CHECK(chip.read_status(0) == 0x4C);
}

// Reading S0 clears the frame flag and reading S1 clears the line flag.

// SRCH stops at the edge: it advances beyond x = 255, reports no match and leaves S8/S9 with the edge coordinate.
TEST_CASE("V9938 search reports the end of the bitmap range", "[v9938]") {
  Rig rig;
  rig.write_register(32, 255); // SX low
  rig.write_register(33, 0);   // SX high
  rig.write_register(34, 0);   // SY low
  rig.write_register(35, 0);   // SY high
  rig.write_register(40, 2);   // NX
  rig.write_register(44, 3);   // target
  rig.write_register(45, 0);   // EQ: equal pixels only

  rig.run_command(0x60);
  CHECK((rig.read_status(2) & 0x10) == 0);
  CHECK(rig.read_status(8) == 0);
  CHECK(rig.read_status(9) == 0xFF);
  CHECK((rig.read_status(2) & 0x01) == 0);
}

// HMMC writes one byte, sets TR while waiting for R44, then resumes once R44 is supplied.
TEST_CASE("V9938 HMMC waits for each CPU colour byte", "[v9938]") {
  Rig rig;
  rig.write_register(40, 6); // NX
  rig.write_register(42, 1); // NY
  rig.write_register(44, 10);
  rig.run_command(0xF0);

  CHECK(rig.chip.vram()[0] == 10);
  CHECK((rig.read_status(2) & 0x81) == 0x81);
  rig.write_register(44, 1);
  rig.dot += 400;
  rig.chip.run_to(rig.dot);
  CHECK(rig.chip.vram()[1] == 1);
  CHECK((rig.read_status(2) & 0x81) == 0x81);
}

// LMMV with two rows is saved mid-operation and restored into a second chip; both continue identically.
