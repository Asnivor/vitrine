// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-II: frame timing per revision, badlines' BA and AEC, the raster interrupt, text drawn where it
// belongs, sprite DMA, and the palette's measured lumas.

#include "devices/video/vic2/vic2.h"
#include "devices/video/vic2/vic2_palette.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

struct Harness {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x10000, 0);
  std::array<std::uint8_t, 0x1000> char_rom{};
  std::array<std::uint8_t, 0x400> color_ram{};
  std::uint8_t cpu_data = 0;
  Vic2 vic;

  explicit Harness(Vic2Revision rev) : vic(rev) {
    for (std::size_t i = 0; i < char_rom.size(); ++i) {
      char_rom[i] = static_cast<std::uint8_t>(0x80 >> (i & 7) | 0x01);
    }
    vic.set_bus({ram.data(), char_rom.data(), color_ram.data(), nullptr, &cpu_data});
    vic.power_on();
  }
  // run to the start of the given line and cycle (that cycle not yet run)
  void run_to(int line, int cycle) {
    for (int guard = 0; guard < 400 * 70; ++guard) {
      const int next_cycle = vic.cycle() >= vic.cycles_per_line() ? 1 : vic.cycle() + 1;
      const int next_line = next_cycle == 1 ? (vic.line() + 1) % vic.lines_per_frame() : vic.line();
      if (next_line == line && next_cycle == cycle) {
        return;
      }
      vic.tick();
    }
    FAIL("never reached the position");
  }
};

int frame_cycles(Vic2Revision rev) {
  Harness h(rev);
  int count = 0;
  int frames = 0;
  int first = -1;
  for (int i = 0; i < 3 * 20000; ++i) {
    h.vic.tick();
    ++count;
    if (h.vic.take_frame_done()) {
      if (frames == 0) {
        first = count;
      } else if (frames == 1) {
        return count - first;
      }
      ++frames;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("Vic2: a frame is lines x cycles for each revision", "[vic2]") {
  CHECK(frame_cycles(Vic2Revision::Ntsc6567R8) == 263 * 65);
  CHECK(frame_cycles(Vic2Revision::Ntsc6567R56A) == 262 * 64);
  CHECK(frame_cycles(Vic2Revision::Pal6569R3) == 312 * 63);
}

TEST_CASE("Vic2: a badline pulls BA from cycle 12 and takes the bus from cycle 15", "[vic2]") {
  Harness h(Vic2Revision::Ntsc6567R8);
  h.vic.write(0x11, 0x1B);  // DEN, 25 rows, YSCROLL 3
  h.run_to(0x33, 1);
  std::vector<int> ba, aec;
  for (int c = 1; c <= 65; ++c) {
    h.vic.tick();
    if (h.vic.ba_low()) {
      ba.push_back(h.vic.cycle());
    }
    if (h.vic.owns_phi2()) {
      aec.push_back(h.vic.cycle());
    }
  }
  REQUIRE(!ba.empty());
  CHECK(ba.front() == 12);
  CHECK(ba.back() == 54);
  CHECK(ba.size() == 43);
  REQUIRE(!aec.empty());
  CHECK(aec.front() == 15);
  CHECK(aec.back() == 54);
  // not a badline: BA stays high
  h.run_to(0x34, 1);
  bool any = false;
  for (int c = 1; c <= 65; ++c) {
    h.vic.tick();
    any = any || h.vic.ba_low();
  }
  CHECK_FALSE(any);
}

TEST_CASE("Vic2: the raster interrupt fires in cycle 1 of its line (cycle 2 for line 0)", "[vic2]") {
  Harness h(Vic2Revision::Pal6569R3);
  h.vic.write(0x12, 100);
  h.vic.write(0x1A, 0x01);
  h.run_to(99, 65 - 2);
  int fired_line = -1, fired_cycle = -1;
  for (int i = 0; i < 200 && fired_line < 0; ++i) {
    h.vic.tick();
    if (h.vic.irq()) {
      fired_line = h.vic.line();
      fired_cycle = h.vic.cycle();
    }
  }
  CHECK(fired_line == 100);
  CHECK(fired_cycle == 1);
  CHECK((h.vic.read(0x19) & 0x81) == 0x81);
  h.vic.write(0x19, 0x01);  // acknowledge
  h.vic.tick();
  CHECK_FALSE(h.vic.irq());
  // line 0
  h.vic.write(0x12, 0);
  h.vic.write(0x11, 0x00);
  h.run_to(0, 1);
  h.vic.tick();
  CHECK_FALSE(h.vic.irq());
  h.vic.tick();
  CHECK(h.vic.irq());
  CHECK(h.vic.raster() == 0);
}

TEST_CASE("Vic2: a character is drawn at the display window's top left", "[vic2]") {
  Harness h(Vic2Revision::Ntsc6567R8);
  h.ram[0x0400] = 1;     // screen code 1 at the top left
  h.color_ram[0] = 1;    // white
  h.vic.write(0x18, 0x14);  // screen $0400, characters $1000 (the ROM)
  h.vic.write(0x20, 14);    // border light blue
  h.vic.write(0x21, 6);     // background blue
  h.vic.write(0x11, 0x1B);
  h.vic.write(0x16, 0x08);  // 40 columns, XSCROLL 0
  // three frames: the third is drawn with the registers set throughout (the vertical border flip-flop
  // powers up clear, so the first frame has no upper border)
  int frames = 0;
  while (frames < 3) {
    h.vic.tick();
    if (h.vic.take_frame_done()) {
      ++frames;
    }
  }
  const std::uint8_t* f = h.vic.frame();
  const int row = (0x33 - h.vic.vblank_first() + h.vic.lines_per_frame()) % h.vic.lines_per_frame();
  const int x0 = 17 * 8;  // the first display column is drawn in cycle 18
  const std::uint8_t pattern = h.char_rom[1 * 8 + 0];
  for (int i = 0; i < 8; ++i) {
    const std::uint8_t want = (pattern & (0x80 >> i)) != 0 ? 1 : 6;
    CHECK(f[row * h.vic.frame_stride() + x0 + i] == want);
  }
  // the pixel before is border; the line above is border
  CHECK(f[row * h.vic.frame_stride() + x0 - 1] == 14);
  CHECK(f[(row - 1) * h.vic.frame_stride() + x0] == 14);
}

TEST_CASE("Vic2: an enabled sprite takes its DMA cycles and is drawn at its X", "[vic2]") {
  Harness h(Vic2Revision::Pal6569R3);
  // sprite 0 at (100, 80), pointer $07F8 -> block $0D ($0340), solid
  h.ram[0x07F8] = 0x0D;
  for (int i = 0; i < 63; ++i) {
    h.ram[0x0340 + i] = 0xFF;
  }
  h.vic.write(0x18, 0x14);
  h.vic.write(0x00, 100);
  h.vic.write(0x01, 80);
  h.vic.write(0x27, 2);  // red
  h.vic.write(0x15, 0x01);
  h.vic.write(0x20, 0);
  h.vic.write(0x11, 0x1B);  // DEN: the display window opens (the border would hide the sprite)
  // in line 80, sprite 0's DMA (P = 58 on PAL) pulls BA in cycles 55-59
  h.run_to(80, 1);
  std::vector<int> ba;
  for (int c = 1; c <= 63; ++c) {
    h.vic.tick();
    if (h.vic.ba_low()) {
      ba.push_back(h.vic.cycle());
    }
  }
  REQUIRE(ba.size() == 5);
  CHECK(ba.front() == 55);
  CHECK(ba.back() == 59);
  int frames = 0;
  while (frames < 3) {
    h.vic.tick();
    if (h.vic.take_frame_done()) {
      ++frames;
    }
  }
  // drawn from line 81, 24 pixels from X = 100 (cycle 15 is X 0)
  const int row = (81 - h.vic.vblank_first() + h.vic.lines_per_frame()) % h.vic.lines_per_frame();
  const int x = 14 * 8 + 100;
  const std::uint8_t* f = h.vic.frame() + row * h.vic.frame_stride();
  CHECK(f[x - 1] == 0);
  CHECK(f[x] == 2);
  CHECK(f[x + 23] == 2);
  CHECK(f[x + 24] == 0);
}

TEST_CASE("Vic2 palette: the measured lumas order the colours, black to white", "[vic2]") {
  const auto& r8 = vic2_signals(Vic2Revision::Ntsc6567R8).mean;
  CHECK(r8[0].luma == 0.0f);
  CHECK(r8[1].luma == 1.0f);
  CHECK(r8[6].luma < r8[2].luma);   // blue darker than red
  CHECK(r8[7].luma > r8[3].luma);   // yellow brighter than cyan
  // the first revisions have 5 levels: red and blue share one
  const auto& r56a = vic2_signals(Vic2Revision::Ntsc6567R56A).mean;
  CHECK(r56a[2].luma == r56a[6].luma);
  CHECK(r8[2].luma != r8[6].luma);
  const auto rgb = vic2_rgb_palette(Vic2Revision::Ntsc6567R8);
  CHECK(rgb[0] == 0xFF000000u);
  CHECK(rgb[1] == 0xFFFFFFFFu);
}

TEST_CASE("Vic2: reset exposes the high raster bit and zeroed IRQ masks", "[vic2]") {
  Harness h(Vic2Revision::Ntsc6567R8);
  CHECK(h.vic.peek(0x11) == 0x80); // reset starts on raster 263, one line past 8-bit $D012
  CHECK(h.vic.peek(0x12) == 0x07);
  CHECK(h.vic.peek(0x15) == 0);
  CHECK(h.vic.peek(0x19) == 0x70);
  CHECK(h.vic.peek(0x1A) == 0xF0);
  CHECK(h.vic.peek(0x1E) == 0);
  CHECK(h.vic.peek(0x1F) == 0);
  CHECK(h.vic.peek(0x18) == 0x01);
}

TEST_CASE("Vic2: raster 256 sets IRQ in cycle 1 and one acknowledgement clears it", "[vic2]") {
  Harness h(Vic2Revision::Pal6569R3);
  h.vic.write(0x11, 0x80);
  h.vic.write(0x12, 0);
  h.vic.write(0x1A, 0x01);
  h.run_to(255, 61);
  int fired_line = -1;
  int fired_cycle = -1;
  for (int index = 0; index < 200 && fired_line < 0; ++index) {
    h.vic.tick();
    if (h.vic.irq()) {
      fired_line = h.vic.line();
      fired_cycle = h.vic.cycle();
    }
  }
  CHECK(fired_line == 256);
  CHECK(fired_cycle == 1);
  CHECK((h.vic.read(0x19) & 0x81) == 0x81);
  h.vic.write(0x19, 0x01);
  h.vic.tick();
  CHECK_FALSE(h.vic.irq());
}

TEST_CASE("Vic2: overlapping sprites raise and latch the sprite collision IRQ", "[vic2]") {
  Harness h(Vic2Revision::Pal6569R3);
  h.ram[0x07F8] = 0x0D;
  h.ram[0x07F9] = 0x0D;
  for (int index = 0; index < 63; ++index) {
    h.ram[0x0340 + index] = 0xFF;
  }
  h.vic.write(0x18, 0x14);
  h.vic.write(0x00, 100);
  h.vic.write(0x01, 80);
  h.vic.write(0x02, 100);
  h.vic.write(0x03, 80);
  h.vic.write(0x27, 2);
  h.vic.write(0x28, 3);
  h.vic.write(0x15, 0x03);
  h.vic.write(0x1A, 0x04);
  h.vic.write(0x11, 0x1B);
  h.vic.write(0x20, 0);
  int frames = 0;
  while (frames < 3) {
    h.vic.tick();
    if (h.vic.take_frame_done()) {
      ++frames;
    }
  }
  CHECK(h.vic.read(0x1E) == 0x03);
  CHECK((h.vic.read(0x19) & 0x04) == 0x04);
  h.vic.write(0x19, 0x04);
  h.vic.tick();
  CHECK_FALSE(h.vic.irq());
}

TEST_CASE("Vic2: reading a sprite collision starts its delayed clear", "[vic2]") {
  Harness h(Vic2Revision::Pal6569R3);
  h.ram[0x07F8] = 0x0D;
  h.ram[0x07F9] = 0x0D;
  for (int index = 0; index < 63; ++index) {
    h.ram[0x0340 + index] = 0xFF;
  }
  h.vic.write(0x18, 0x14);
  h.vic.write(0x00, 100);
  h.vic.write(0x01, 80);
  h.vic.write(0x02, 100);
  h.vic.write(0x03, 80);
  h.vic.write(0x27, 2);
  h.vic.write(0x28, 3);
  h.vic.write(0x15, 0x03);
  h.vic.write(0x11, 0x1B);
  int frames = 0;
  while (frames < 3) {
    h.vic.tick();
    if (h.vic.take_frame_done()) {
      ++frames;
    }
  }
  CHECK(h.vic.read(0x1E) == 0x03);
  h.vic.tick();
  h.vic.tick();
  h.vic.tick();
  CHECK(h.vic.peek(0x1E) == 0);
}

TEST_CASE("Vic2: a saved cycle continues identically in a second chip", "[vic2]") {
  Harness board(Vic2Revision::Pal6569R3);
  board.vic.write(0x11, 0x1B);
  board.vic.write(0x12, 100);
  board.vic.write(0x1A, 0x01);
  board.run_to(50, 20);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  board.vic.sync_state(writer);
  Harness other(Vic2Revision::Pal6569R3);
  other.vic.write(0x11, 0x1B);
  other.vic.write(0x12, 100);
  other.vic.write(0x1A, 0x01);
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.vic.sync_state(reader);
  for (int index = 0; index < 400; ++index) {
    board.vic.tick();
    other.vic.tick();
  }
  CHECK(board.vic.line() == other.vic.line());
  CHECK(board.vic.cycle() == other.vic.cycle());
  CHECK(board.vic.raster() == other.vic.raster());
  CHECK(board.vic.irq() == other.vic.irq());
  CHECK(board.vic.read(0x19) == other.vic.read(0x19));
}
