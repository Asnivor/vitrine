// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TED on its own: a bus with 64K of RAM and no CPU (its cycles pass idle), registers poked as a program would.

#include "devices/video/ted7360/ted7360.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

namespace {

using vitrine::devices::TedFetch;

struct Bus;
using Ted = vitrine::devices::Ted7360<Bus>;

struct Bus {
  std::array<std::uint8_t, 0x10000> ram{};
  int cpu_cycles = 0, held_cycles = 0, halves = 0;
  bool irq = false;
  int sound = 0, sound_changes = 0;
  void ted_half(bool) { ++halves; }
  void cpu_cycle(bool rdy_low) {
    ++cpu_cycles;
    held_cycles += rdy_low ? 1 : 0;
  }
  std::uint8_t ted_fetch(std::uint16_t a, TedFetch) { return ram[a]; }
  void ted_irq(bool level) { irq = level; }
  void ted_sound(int level) {
    if (level != sound) {
      ++sound_changes;
    }
    sound = level;
  }
};

// Runs the TED to its next frame end; the single cycles it took.
int run_frame(Ted& ted) {
  int n = 0;
  do {
    ted.clock();
    ++n;
  } while (!ted.take_frame_done() && n < 100000);
  return n;
}

} // namespace

TEST_CASE("TED: a PAL frame is 312 lines of 57 single cycles, an NTSC one 262", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  (void)run_frame(ted);
  CHECK(run_frame(ted) == 312 * 57);
  CHECK(ted.frame_rows() == 312);
  ted.write(0x07, 0x48);  // NTSC
  (void)run_frame(ted);
  CHECK(run_frame(ted) == 262 * 57);
  CHECK(ted.frame_rows() == 262);
  CHECK(ted.single_clock_length() == 16);
}

TEST_CASE("TED: the CPU gets double clock outside the display, single clock with $FF13 bit 1", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.write(0x06, 0x00);  // the display off: no DMA, only the DRAM refresh takes cycles
  (void)run_frame(ted);
  bus.cpu_cycles = 0;
  (void)run_frame(ted);
  // 114 halves a line, less the 5 refresh cycles (single clock from column 74 to 84)
  CHECK(bus.cpu_cycles == 312 * (114 - 5));
  ted.write(0x13, 0x02);  // force single clock
  (void)run_frame(ted);
  bus.cpu_cycles = 0;
  (void)run_frame(ted);
  CHECK(bus.cpu_cycles == 312 * 57);
}

TEST_CASE("TED: the character DMA halts the CPU on bad lines", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.write(0x06, 0x1B);  // the display on, 25 rows, scroll 3
  (void)run_frame(ted);
  bus.cpu_cycles = 0;
  bus.held_cycles = 0;
  (void)run_frame(ted);
  // 25 attribute lines and 25 character lines take 40 cycles each, and the display's single clock takes the rest
  CHECK(bus.cpu_cycles < 312 * (114 - 5) - 200 * 50);
  CHECK(bus.held_cycles > 0);
}

TEST_CASE("TED: timer 1 counts down at single clock, reloads and raises its interrupt", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.write(0x0A, 0x08);  // timer 1's interrupt enabled
  ted.write(0x00, 0x00);
  ted.write(0x01, 0x10);  // $1000, started
  for (int i = 0; i < 0x0FFF; ++i) {
    ted.clock();
  }
  CHECK_FALSE(bus.irq);
  ted.clock();
  ted.clock();
  CHECK(bus.irq);
  CHECK((ted.read(0x09) & 0x88) == 0x88);
  ted.write(0x09, 0x08);  // acknowledged
  CHECK_FALSE(bus.irq);
  CHECK((ted.peek(0x01) << 8 | ted.peek(0x00)) > 0x0F00);  // reloaded
}

TEST_CASE("TED: the raster interrupt comes on its line", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.write(0x0B, 100);
  ted.write(0x0A, 0x02);
  int guard = 0;
  while (!bus.irq && ++guard < 100000) {
    ted.clock();
  }
  CHECK(bus.irq);
  CHECK(ted.video_line() == 100);
}

TEST_CASE("TED: a voice's square wave has the period its frequency register gives", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.write(0x0E, 0x00);  // voice 1: the reload 1024 - 0 ... value $300 (FF12 bits 0-1 = 3)
  ted.write(0x12, 0x03);
  ted.write(0x11, 0x18);  // voice 1 on, volume 8
  bus.sound_changes = 0;
  // $3FE - $300 = 255 sound clocks (single clock / 4) a half period
  for (int i = 0; i < 4 * 255 * 20; ++i) {
    ted.clock();
  }
  // (each edge is two steps: the output stage averages two samples)
  CHECK(bus.sound_changes >= 32);
  CHECK(bus.sound_changes <= 44);
}

TEST_CASE("TED: the keyboard latch reads the rows $FD30 and the write select", "[ted7360]") {
  Bus bus;
  Ted ted(bus);
  ted.keyboard[3] = 0xFE;   // a key in row 3
  ted.keyboard[10] = 0xBF;  // joystick 1's fire
  ted.keyboard_select = 0xFFF7;
  ted.write(0x08, 0xFF);
  CHECK(ted.read(0x08) == 0xFE);
  ted.keyboard_select = 0xFFFF;
  ted.write(0x08, 0xFB);  // joystick 1
  CHECK(ted.read(0x08) == 0xBF);
  CHECK(ted.keyboard_latched);
}
