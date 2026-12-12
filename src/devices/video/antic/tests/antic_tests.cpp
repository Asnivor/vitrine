// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// ANTIC (devices/video/antic): a display list of blank lines, a mode 2 line and JVB through a test bus, the DMA
// cycles it steals, the characters it draws, the DLI's cycle, WSYNC and VCOUNT.

#include "devices/video/antic/antic.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <vector>

using namespace vitrine::devices;

namespace {

struct Bus {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(65536, 0);
  std::uint8_t last = 0xFF;
  std::uint8_t antic_read(std::uint16_t a) { return last = ram[a]; }
  [[nodiscard]] std::uint8_t bus_data() const { return last; }
};

struct Rig {
  Bus bus;
  Antic antic;
  Gtia gtia;
  std::array<std::array<bool, 114>, 312> busy{};
  std::vector<std::pair<int, int>> nmis;
  Rig() {
    // the display list at $1000: 8 blank lines (with a DLI), a mode 2 line from $2000, JVB
    const std::uint8_t dl[] = {0xF0, 0x42, 0x00, 0x20, 0x41, 0x00, 0x10};
    std::copy(std::begin(dl), std::end(dl), bus.ram.begin() + 0x1000);
    bus.ram[0x2000] = 0x01;  // character 1 at the left
    for (int row = 0; row < 8; ++row) {
      bus.ram[0xE008 + row] = 0xF0;  // its left half lit
    }
    antic.write(0x02, 0x00, gtia);
    antic.write(0x03, 0x10, gtia);
    antic.write(0x09, 0xE0, gtia);
    antic.write(0x00, 0x22, gtia);  // the display list, a normal playfield
    antic.write(0x0E, 0x80, gtia);  // DLIs
    gtia.write(0x18, 0x94, 0);
    gtia.write(0x17, 0x0F, 0);
  }
  void frame() {
    for (int i = 0; i < 114 * 262; ++i) {
      const int x = antic.x(), y = antic.y();
      busy[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] = antic.step(bus, gtia);
      if (antic.take_nmi()) {
        nmis.emplace_back(y, x);
      }
      antic.advance(gtia);
    }
  }
  [[nodiscard]] int busy_cycles(int y) const {
    int n = 0;
    for (const bool b : busy[static_cast<std::size_t>(y)]) {
      n += b ? 1 : 0;
    }
    return n;
  }
};

}  // namespace

TEST_CASE("ANTIC: a mode 2 line's DMA, its characters and its DLI", "[antic]") {
  Rig r;
  r.frame();  // (the display list starts at line 8 of the next frame)
  r.nmis.clear();
  r.frame();
  // line 16 is the mode line's first: the instruction, its address, 40 names, 40 characters and one refresh cycle
  // (the playfield's fetches leave room for only the first)
  CHECK(r.busy_cycles(16) == 1 + 2 + 40 + 40 + 1);
  // its later lines fetch only the characters, and all nine refresh cycles fit between them
  CHECK(r.busy_cycles(17) == 40 + 9);
  // a blank line: refresh only
  CHECK(r.busy_cycles(12) == 9);
  // the DLI on the blank lines' last line, at cycle 8
  REQUIRE(!r.nmis.empty());
  CHECK(r.nmis.front() == std::pair<int, int>{15, 8});
  // the character: PF1's luminance over PF2 for its lit half, the playfield from colour clock 48
  const auto* f = r.gtia.frame();
  const auto at = [&](int y, int cc, int half) {
    return f[(y - Gtia::kFirstLine) * Gtia::kWidth + (cc - Gtia::kFirstVisible) * 2 + half];
  };
  CHECK(at(16, 47, 1) == 0x00);  // the border (COLBK)
  CHECK(at(16, 48, 0) == 0x9E);  // the lit half: PF2's hue, PF1's luminance (its bit 0 dropped)
  CHECK(at(16, 49, 1) == 0x9E);
  CHECK(at(16, 50, 0) == 0x94);  // the dark half: PF2
  CHECK(at(16, 52, 0) == 0x94);  // the next character (0, blank)
}

TEST_CASE("ANTIC: WSYNC lets go at cycle 105, VCOUNT counts pairs of lines", "[antic]") {
  Rig r;
  for (int i = 0; i < 114 * 40 + 20; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    r.antic.advance(r.gtia);
  }
  CHECK(r.antic.read(0x0B) == 20);  // line 40
  r.antic.write(0x0A, 0, r.gtia);  // (at cycle 20)
  int pulled = -1, releasing = -1;
  for (int i = 0; i < 114; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    if (r.antic.wsync_releasing() && releasing < 0) {
      releasing = r.antic.x();
      r.antic.wsync_done();
    }
    if (r.antic.wsync_assert_tick()) {
      pulled = r.antic.x();
    }
    r.antic.advance(r.gtia);
  }
  CHECK(pulled == 22);      // RDY pulled after the second cycle on, holding the read made then
  CHECK(releasing == 105);  // and that read is made at cycle 105
  // written at cycle 104: too late, the next line's 105
  for (int i = 0; i < 84; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    r.antic.advance(r.gtia);
  }
  REQUIRE(r.antic.x() == 104);
  const int line = r.antic.y();
  r.antic.write(0x0A, 0, r.gtia);
  releasing = -1;
  int releasing_line = -1;
  for (int i = 0; i < 230; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    if (r.antic.wsync_releasing() && releasing < 0) {
      releasing = r.antic.x();
      releasing_line = r.antic.y();
      r.antic.wsync_done();
    }
    (void)r.antic.wsync_assert_tick();
    r.antic.advance(r.gtia);
  }
  CHECK(releasing == 105);
  CHECK(releasing_line == line + 1);
}
