// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS9918A family against its data manual: the ports, the frame flag, each mode drawn, sprites and their
// flags, and the VRAM access slots.

#include "devices/video/tms9918/tms9918.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using vitrine::devices::Tms9918;

namespace {

// A chip driven by a CPU whose accesses come `step` dots apart.
struct Bench {
  Tms9918 vdp;
  std::int64_t t = 0;
  explicit Bench(Tms9918::Model m = Tms9918::Model::Tms9929A, bool ideal = true) : vdp(m) { vdp.set_ideal_timing(ideal); }

  void reg(int r, std::uint8_t v) {
    vdp.write_control(v, t += 40);
    vdp.write_control(static_cast<std::uint8_t>(0x80 | r), t += 40);
  }
  void poke(std::uint16_t a, std::initializer_list<std::uint8_t> bytes) {
    vdp.write_control(static_cast<std::uint8_t>(a), t += 40);
    vdp.write_control(static_cast<std::uint8_t>(0x40 | (a >> 8)), t += 40);
    for (const auto b : bytes) {
      vdp.write_data(b, t += 40);
    }
  }
  std::uint8_t peek(std::uint16_t a) {
    vdp.write_control(static_cast<std::uint8_t>(a), t += 40);
    vdp.write_control(static_cast<std::uint8_t>(a >> 8), t += 40);
    return vdp.read_data(t += 40);
  }
  // runs to the end of the frame the chip is in
  void frame() {
    t = vdp.frame_start() + vdp.frame_dots();
    vdp.run_to(t);
  }
  [[nodiscard]] std::uint32_t px(int x, int y) const {
    return vdp.pixels()[static_cast<std::size_t>(y) * Tms9918::kVisibleWidth + static_cast<std::size_t>(x)];
  }
  // a pixel of the 256 x 192 display
  [[nodiscard]] std::uint32_t at(int x, int y) const { return px(Tms9918::kLeftBorder + x, vdp.top_border() + y); }
};

const auto kPalette = Tms9918::palette(Tms9918::Palette::Datasheet);

// Graphics I: names at &1800, colours at &2000, patterns at 0, sprites at &1B00 and &3800; backdrop dark blue.
void graphics1(Bench& b) {
  b.reg(0, 0x00);
  b.reg(1, 0xC0);
  b.reg(2, 0x06);
  b.reg(3, 0x80);
  b.reg(4, 0x00);
  b.reg(5, 0x36);
  b.reg(6, 0x07);
  b.reg(7, 0x04);
  b.poke(0x1B00, {208});  // no sprites
}

} // namespace

TEST_CASE("TMS9918: VRAM through the ports, with the read-ahead", "[tms9918]") {
  Bench b;
  b.poke(0x1234, {0x11, 0x22, 0x33});
  CHECK(b.vdp.peek_vram(0x1234) == 0x11);
  CHECK(b.vdp.peek_vram(0x1236) == 0x33);
  // a read set-up reads ahead: the first read gives &1234's byte
  CHECK(b.peek(0x1234) == 0x11);
  CHECK(b.vdp.read_data(b.t += 40) == 0x22);
  CHECK(b.vdp.address() == 0x1237);
  // the first control byte goes into the address at once
  b.vdp.write_control(0x55, b.t += 40);
  CHECK((b.vdp.address() & 0xFF) == 0x55);
  // a status read resets the byte latch: the next byte is a first byte again
  (void)b.vdp.read_status(b.t += 40);
  b.reg(7, 0x1F);
  CHECK(b.vdp.reg(7) == 0x1F);
  // registers keep only their bits
  b.reg(4, 0xFF);
  CHECK(b.vdp.reg(4) == 0x07);
}

TEST_CASE("TMS9918: frame lengths and the frame flag's moment", "[tms9918]") {
  Bench pal;
  CHECK(pal.vdp.frame_dots() == 342 * 313);
  Bench ntsc(Tms9918::Model::Tms9918A);
  CHECK(ntsc.vdp.frame_dots() == 342 * 262);

  // F at dot 300 of the last display line, every frame; /INT only with IE
  const std::int64_t f = static_cast<std::int64_t>(pal.vdp.top_border() + 191) * 342 + Tms9918::kFrameFlagDot;
  CHECK(pal.vdp.next_event() == f);
  pal.vdp.run_to(f - 1);
  CHECK((pal.vdp.status() & 0x80) == 0);
  pal.vdp.run_to(f + 1);
  CHECK((pal.vdp.status() & 0x80) != 0);
  CHECK_FALSE(pal.vdp.interrupt());
  pal.t = f + 2;
  pal.reg(1, 0x20);
  CHECK(pal.vdp.interrupt());
  CHECK((pal.vdp.read_status(pal.t += 40) & 0x80) != 0);
  CHECK_FALSE(pal.vdp.interrupt());
  CHECK(pal.vdp.next_event() == f + pal.vdp.frame_dots());
}

TEST_CASE("TMS9918: a status read as F is raised loses it", "[tms9918]") {
  Bench b;
  const std::int64_t f = static_cast<std::int64_t>(b.vdp.top_border() + 191) * 342 + Tms9918::kFrameFlagDot;
  CHECK((b.vdp.read_status(f) & 0x80) == 0);
  CHECK((b.vdp.status() & 0x80) == 0);
  CHECK((b.vdp.read_status(f + 10) & 0x80) == 0);
}

TEST_CASE("TMS9918: Graphics I draws names, patterns and colours, the backdrop round them", "[tms9918]") {
  Bench b;
  graphics1(b);
  b.poke(0x0008, {0xF0});        // pattern 1, row 0
  b.poke(0x2000, {0xF1});        // characters 0-7: white on black
  b.poke(0x1800, {0x01, 0x01});  // the top-left two characters
  b.frame();
  b.frame();
  CHECK(b.at(0, 0) == kPalette[15]);
  CHECK(b.at(3, 0) == kPalette[15]);
  CHECK(b.at(4, 0) == kPalette[1]);
  CHECK(b.at(8, 0) == kPalette[15]);
  CHECK(b.at(0, 1) == kPalette[1]);
  CHECK(b.px(0, 0) == kPalette[4]);                                       // the top border
  CHECK(b.px(Tms9918::kLeftBorder - 1, b.vdp.top_border()) == kPalette[4]);  // the left border
  // colour 0 is the backdrop
  b.poke(0x2000, {0xF0});
  b.frame();
  CHECK(b.at(4, 0) == kPalette[4]);
  // with the display blanked, the backdrop everywhere
  b.reg(1, 0x80);
  b.frame();
  CHECK(b.at(0, 0) == kPalette[4]);
}

TEST_CASE("TMS9918: text mode is 40 columns of 6 in register 7's colours", "[tms9918]") {
  Bench b;
  b.reg(1, 0xD0);
  b.reg(2, 0x00);
  b.reg(4, 0x01);  // patterns at &0800
  b.reg(7, 0xF4);
  b.poke(0x0808, {0xFC});
  b.poke(0x0000, {0x01, 0x00, 0x01});
  b.frame();
  b.frame();
  CHECK(b.at(5, 0) == kPalette[4]);   // the 6 extra border pixels on the left
  CHECK(b.at(6, 0) == kPalette[15]);  // column 0
  CHECK(b.at(11, 0) == kPalette[15]);
  CHECK(b.at(12, 0) == kPalette[4]);  // column 1: character 0
  CHECK(b.at(18, 0) == kPalette[15]); // column 2
  CHECK(b.at(250, 0) == kPalette[4]); // the 10 on the right
}

TEST_CASE("TMS9918: Graphics II thirds and its table masks", "[tms9918]") {
  Bench b;
  b.reg(0, 0x02);
  b.reg(1, 0xC0);
  b.reg(2, 0x06);
  b.reg(3, 0xFF);  // colours at &2000, all three thirds
  b.reg(4, 0x03);  // patterns at 0, all three thirds
  b.reg(5, 0x36);
  b.reg(7, 0x00);
  b.poke(0x1B00, {208});
  b.poke(0x0800, {0xFF});  // the second third's character 0, row 0
  b.poke(0x2800, {0x21});
  b.poke(0x2000, {0x31});
  b.frame();
  b.frame();
  CHECK(b.at(0, 64) == kPalette[2]);
  CHECK(b.at(0, 0) == kPalette[1]);  // the first third's character 0: pattern 0, background 1
  // pattern mask bits off: the second third reads the first's patterns (&0000: no pixels; its colours still its own)
  b.reg(4, 0x00);
  b.frame();
  CHECK(b.at(0, 64) == kPalette[1]);
  // colour mask bits off too: the first third's colours
  b.reg(3, 0x80);
  b.reg(4, 0x03);
  b.frame();
  CHECK(b.at(0, 64) == kPalette[3]);
}

TEST_CASE("TMS9918: multicolour mode's 4x4 blocks", "[tms9918]") {
  Bench b;
  b.reg(1, 0xC8);
  b.reg(2, 0x06);
  b.reg(4, 0x00);
  b.reg(5, 0x36);
  b.reg(7, 0x01);
  b.poke(0x1B00, {208});
  b.poke(0x1800, {0x02});
  b.poke(0x0010, {0x2A, 0x5C});  // character 2: rows 0-3, then 4-7
  b.frame();
  b.frame();
  CHECK(b.at(0, 0) == kPalette[2]);
  CHECK(b.at(4, 3) == kPalette[10]);
  CHECK(b.at(0, 4) == kPalette[5]);
  CHECK(b.at(7, 4) == kPalette[12]);
}

TEST_CASE("TMS9918: sprites: four to a line, the fifth flagged with its number", "[tms9918]") {
  Bench b;
  graphics1(b);
  b.poke(0x3800, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
  b.poke(0x1B00, {9, 0, 0, 15, 9, 20, 0, 15, 9, 40, 0, 15, 9, 60, 0, 15, 9, 80, 0, 15, 208});
  b.frame();
  b.frame();
  CHECK(b.at(0, 10) == kPalette[15]);   // a sprite at Y shows from line Y + 1
  CHECK(b.at(0, 9) != kPalette[15]);
  CHECK(b.at(60, 10) == kPalette[15]);
  CHECK(b.at(80, 10) != kPalette[15]);  // the fifth isn't shown
  const auto s = b.vdp.read_status(b.t += 40);
  CHECK((s & 0x40) != 0);
  CHECK((s & 0x1F) == 4);
  CHECK((s & 0x20) == 0);  // no collision
  // without a fifth the number is the last sprite looked at: the terminator's
  b.poke(0x1B00 + 8, {208});
  b.frame();
  const auto s2 = b.vdp.read_status(b.t += 40);
  CHECK((s2 & 0x40) == 0);
  CHECK((s2 & 0x1F) == 2);
}

TEST_CASE("TMS9918: sprite collisions, the early clock and magnification", "[tms9918]") {
  Bench b;
  graphics1(b);
  b.poke(0x3800, {0x80, 0, 0, 0, 0, 0, 0, 0});
  // two sprites, the second transparent, overlapping at x = 100
  b.poke(0x1B00, {50, 100, 0, 15, 50, 100, 0, 0, 208});
  b.frame();
  b.frame();
  CHECK((b.vdp.read_status(b.t += 40) & 0x20) != 0);
  // apart: none
  b.poke(0x1B00, {50, 100, 0, 15, 50, 110, 0, 0, 208});
  b.frame();
  (void)b.vdp.read_status(b.t += 40);
  b.frame();
  CHECK((b.vdp.read_status(b.t += 40) & 0x20) == 0);
  // the early clock: 32 to the left
  b.poke(0x1B00, {50, 40, 0, 0x8F, 208});
  b.frame();
  CHECK(b.at(8, 51) == kPalette[15]);
  CHECK(b.at(40, 51) != kPalette[15]);
  // magnified: each pixel two wide and two high
  b.reg(1, 0xC1);
  b.poke(0x1B00, {50, 40, 0, 15, 208});
  b.frame();
  CHECK(b.at(40, 51) == kPalette[15]);
  CHECK(b.at(41, 52) == kPalette[15]);
  CHECK(b.at(42, 51) != kPalette[15]);
  CHECK(b.at(40, 53) != kPalette[15]);
}

TEST_CASE("TMS9918: the CPU's accesses wait for the chip's slots", "[tms9918]") {
  Bench b(Tms9918::Model::Tms9929A, false);
  graphics1(b);
  b.frame();
  // in the display of a graphics mode: two writes 2 dots apart, the first is lost
  const std::int64_t line = b.vdp.frame_start() + static_cast<std::int64_t>(b.vdp.top_border() + 20) * 342;
  b.vdp.write_control(0x00, line + 20);
  b.vdp.write_control(0x50, line + 22);  // &1000 for writing
  b.vdp.run_to(line + 100);
  b.vdp.write_data(0xAA, line + 100);
  b.vdp.write_data(0xBB, line + 102);
  b.vdp.run_to(line + 200);
  CHECK(b.vdp.lost_accesses() == 1);
  CHECK(b.vdp.peek_vram(0x1000) == 0xBB);
  CHECK(b.vdp.address() == 0x1001);
  // 32 dots apart (the slot spacing), both
  b.vdp.write_data(0x11, line + 200);
  b.vdp.write_data(0x22, line + 236);
  b.vdp.run_to(line + 300);
  CHECK(b.vdp.peek_vram(0x1001) == 0x11);
  CHECK(b.vdp.peek_vram(0x1002) == 0x22);
  // in the bottom border the slots come every few dots: 12 apart, both
  const std::int64_t border = b.vdp.frame_start() + static_cast<std::int64_t>(b.vdp.top_border() + 200) * 342;
  b.vdp.write_data(0x33, border + 100);
  b.vdp.write_data(0x44, border + 112);
  b.vdp.run_to(border + 200);
  CHECK(b.vdp.peek_vram(0x1003) == 0x33);
  CHECK(b.vdp.peek_vram(0x1004) == 0x44);
  CHECK(b.vdp.lost_accesses() == 1);
}

TEST_CASE("TMS9918: its state round-trips", "[tms9918]") {
  Bench a;
  graphics1(a);
  a.poke(0x0100, {1, 2, 3});
  a.vdp.run_to(a.t + 5000);
  std::vector<std::byte> bytes;
  auto w = vitrine::emu::StateArchive::writer(bytes);
  a.vdp.sync_state(w);
  Tms9918 c;
  auto r = vitrine::emu::StateArchive::reader(bytes);
  c.sync_state(r);
  CHECK(c.peek_vram(0x0101) == 2);
  CHECK(c.reg(7) == 0x04);
  CHECK(c.next_event() == a.vdp.next_event());
  CHECK(c.line() == a.vdp.line());
}
