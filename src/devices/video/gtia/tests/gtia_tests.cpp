// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// GTIA (devices/video/gtia): a player at its position and widths, priority, collisions and HITCLR, high resolution
// and GTIA mode 9.

#include "devices/video/gtia/gtia.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr int kLine = 100;

std::uint8_t pixel(const Gtia& g, int cc, int half = 0) {
  return g.frame()[(kLine - Gtia::kFirstLine) * Gtia::kWidth + (cc - Gtia::kFirstVisible) * 2 + half];
}

// A line with the registers written before it (in the last line's blanking) and the playfield set.
void line(Gtia& g, bool hires = false) {
  g.begin_line(kLine, hires, false);
}

}  // namespace

TEST_CASE("GTIA: a player at its position, at each width, over the background", "[gtia]") {
  Gtia g;
  g.begin_line(kLine - 1, false, false);
  g.write(0x1A, 0x00, 0);   // COLBK black
  g.write(0x12, 0x46, 0);   // COLPM0
  g.write(0x00, 100, 0);    // HPOSP0
  g.write(0x0D, 0x81, 0);   // GRAFP0: its first and last pixels
  g.end_line();
  line(g);
  g.render_to(228);
  CHECK(pixel(g, 99) == 0x00);
  CHECK(pixel(g, 100) == 0x46);
  CHECK(pixel(g, 101) == 0x00);
  CHECK(pixel(g, 107) == 0x46);
  CHECK(pixel(g, 108) == 0x00);
  g.end_line();
  // quadruple width (SIZEP0 = 3): each bit four colour clocks
  g.write(0x08, 3, 0);
  g.end_line();
  line(g);
  g.render_to(228);
  CHECK(pixel(g, 103) == 0x46);
  CHECK(pixel(g, 104) == 0x00);
  CHECK(pixel(g, 128) == 0x46);
  CHECK(pixel(g, 131) == 0x46);
  CHECK(pixel(g, 132) == 0x00);
}

TEST_CASE("GTIA: priority, and collisions with the playfield and HITCLR", "[gtia]") {
  Gtia g;
  g.begin_line(kLine - 1, false, false);
  g.write(0x16, 0x28, 0);  // COLPF0
  g.write(0x12, 0x46, 0);  // COLPM0
  g.write(0x00, 60, 0);
  g.write(0x0D, 0xFF, 0);
  g.write(0x1B, 0x01, 0);  // players over the playfield
  g.end_line();
  line(g);
  for (int cc = 64; cc < 80; ++cc) {
    g.playfield()[cc] = Gtia::kPF0;
  }
  g.render_to(228);
  CHECK(pixel(g, 63) == 0x46);
  CHECK(pixel(g, 64) == 0x46);  // the player in front
  CHECK(pixel(g, 70) == 0x28);
  CHECK((g.peek(0x04) & 1) != 0);  // P0PF: PF0
  g.end_line();
  // playfield over the players (PRIOR 4)
  g.write(0x1B, 0x04, 0);
  g.write(0x1E, 0, 0);  // HITCLR
  g.end_line();
  line(g);
  g.render_to(6);  // (HITCLR takes effect three colour clocks after its write)
  CHECK(g.peek(0x04) == 0);
  for (int cc = 64; cc < 80; ++cc) {
    g.playfield()[cc] = Gtia::kPF0;
  }
  g.render_to(228);
  CHECK(pixel(g, 64) == 0x28);
  CHECK(pixel(g, 63) == 0x46);
}

TEST_CASE("GTIA: high resolution takes PF2's hue and PF1's luminance; mode 9's 16 luminances", "[gtia]") {
  Gtia g;
  g.begin_line(kLine - 1, true, false);
  g.write(0x17, 0x0C, 0);  // COLPF1: luminance C
  g.write(0x18, 0x94, 0);  // COLPF2: blue
  g.end_line();
  g.begin_line(kLine, true, false);
  for (int cc = 48; cc < 208; ++cc) {
    g.playfield()[cc] = Gtia::kPF2;
  }
  g.an()[50] = 2;  // the left pixel of colour clock 50
  g.render_to(228);
  CHECK(pixel(g, 49, 0) == 0x94);
  CHECK(pixel(g, 50, 0) == 0x9C);
  CHECK(pixel(g, 50, 1) == 0x94);
  g.end_line();
  // GTIA mode 9: COLBK's hue, each pair of colour clocks a luminance
  g.write(0x1A, 0x60, 0);
  g.write(0x1B, 0x40, 0);
  g.end_line();
  g.begin_line(kLine, true, false);
  for (int cc = 48; cc < 208; ++cc) {
    g.playfield()[cc] = Gtia::kPF2;
  }
  g.an()[60] = 2;  // a luminance of 2*4 + 1 = 9 across 60-61
  g.an()[61] = 1;
  g.render_to(228);
  CHECK(pixel(g, 60) == 0x69);
  CHECK(pixel(g, 61) == 0x69);
  CHECK(pixel(g, 62) == 0x60);
}

TEST_CASE("GTIA: reset clears registers, colours and sprite state", "[gtia]") {
  Gtia g;
  g.write(0x12, 0x46, 0);
  g.write(0x00, 100, 0);
  g.write(0x0D, 0xFF, 0);
  g.reset();
  CHECK(g.reg(0x12) == 0);
  CHECK(g.reg(0x00) == 0);
  CHECK(g.reg(0x0D) == 0);
  g.begin_line(kLine, false, false);
  g.render_to(228);
  CHECK(pixel(g, 100) == 0);
  CHECK(g.peek(0x04) == 0);
  CHECK(g.speaker() == false);
}

TEST_CASE("GTIA: console lines and the joystick trigger latch", "[gtia]") {
  Gtia g;
  g.set_console(0x05);
  g.set_trigger(0, true);
  g.write(0x1D, 0x04, 0); // GRACTL: latch triggers on reads
  g.end_line();
  g.begin_line(kLine, false, false);
  CHECK(g.peek(0x10) == 0);
  g.set_trigger(0, false);
  g.write(0x1D, 0x00, 0);
  g.write(0x1D, 0x04, 0);
  CHECK(g.peek(0x10) == 1);
  g.write(0x1F, 0x09, 0);
  CHECK(g.console_out() == 0x09);
  CHECK(g.peek(0x1F) == 0x02);
  CHECK(g.speaker());
}

TEST_CASE("GTIA: player and player collision registers show the overlapping sprites", "[gtia]") {
  Gtia g;
  g.begin_line(kLine - 1, false, false);
  g.write(0x00, 70, 0);
  g.write(0x01, 70, 0);
  g.write(0x0D, 0xFF, 0);
  g.write(0x0E, 0xFF, 0);
  g.end_line();
  line(g);
  g.render_to(228);
  CHECK(g.peek(0x0C) == 2);
  CHECK(g.peek(0x0D) == 1);
}
