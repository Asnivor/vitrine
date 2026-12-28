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

TEST_CASE("ANTIC: cold reset values and warm reset scope", "[antic]") {
  Gtia gtia;
  Antic antic;

  CHECK(antic.x() == 0);
  CHECK(antic.y() == 0);
  CHECK(antic.dmactl() == 0);
  CHECK(antic.nmien() == 0);
  CHECK(antic.read(0x0F) == 0x7F);

  antic.write(0x02, 0x34, gtia);
  antic.write(0x03, 0x12, gtia);
  antic.write(0x00, 0x22, gtia);
  antic.write(0x0E, 0xC0, gtia);
  antic.reset_warm();
  // The warm RESET line clears counters, DMACTL and NMIEN but keeps the display-list pointer.
  CHECK(antic.x() == 0);
  CHECK(antic.y() == 0);
  CHECK(antic.dmactl() == 0);
  CHECK(antic.nmien() == 0);
  CHECK(antic.dlist() == 0x1234);
}

TEST_CASE("ANTIC: DMA and display register writes keep only datasheet masks", "[antic]") {
  Gtia gtia;
  Antic antic;
  antic.write(0x02, 0x34, gtia);
  antic.write(0x03, 0x12, gtia);
  antic.write(0x00, 0xFF, gtia);
  antic.write(0x01, 0xFF, gtia);
  antic.write(0x04, 0xFF, gtia);
  antic.write(0x05, 0xFF, gtia);
  antic.write(0x07, 0xFF, gtia);
  antic.write(0x0E, 0xFF, gtia);

  // DMACTL is 6 bits, CHACTL 3 bits, H/VSCROL 4 bits, PMBASE 6 bits and NMIEN 2 bits.
  CHECK(antic.dlist() == 0x1234);
  CHECK(antic.dmactl() == 0x3F);
  CHECK(antic.reg(0x01) == 0x07);
  CHECK(antic.reg(0x04) == 0x0F);
  CHECK(antic.reg(0x05) == 0x0F);
  CHECK(antic.reg(0x07) == 0xFC);
  CHECK(antic.nmien() == 0xC0);
}

TEST_CASE("ANTIC: CHBASE applies after its two cycle delay", "[antic]") {
  Rig r;
  r.antic.write(0x09, 0xE0, r.gtia);
  CHECK(r.antic.reg(0x09) == 0);

  (void)r.antic.step(r.bus, r.gtia);
  r.antic.advance(r.gtia);
  CHECK(r.antic.reg(0x09) == 0);

  (void)r.antic.step(r.bus, r.gtia);
  r.antic.advance(r.gtia);
  // CHBASE is latched on the second cycle, leaving one immediate cycle and one delay cycle.
  CHECK(r.antic.reg(0x09) == 0xE0);
}

TEST_CASE("ANTIC: VCOUNT wraps from the selected line count", "[antic]") {
  Gtia gtia;
  Antic pal;
  pal.set_pal(true);
  for (int i = 0; i < 114 * 311 + 112; ++i) {
    pal.advance(gtia);
  }
  // At cycle 112 in line 311 the half-line VCOUNT sees cycle 112 and wraps to line 0.
  CHECK(pal.read(0x0B) == 0);
}

TEST_CASE("ANTIC: frame end is raised at line 248 and PAL reaches 312 lines", "[antic]") {
  Gtia gtia;
  Antic antic;
  antic.set_pal(true);

  for (int i = 0; i < 114 * 248; ++i) {
    antic.advance(gtia);
  }
  CHECK(antic.y() == 248);
  CHECK(antic.take_frame_end());
  CHECK(!antic.take_frame_end());

  while (antic.y() != 0) {
    antic.advance(gtia);
  }
  CHECK(antic.y() == 0);
  CHECK(antic.lines() == 312);
}

TEST_CASE("ANTIC: NMIRES clears status and RESET NMI appears at vertical blank", "[antic]") {
  Rig r;
  r.antic.write(0x0F, 0, r.gtia);
  // $D40F is the acknowledgement register; it clears status to $1F outside cycle 7.
  CHECK(r.antic.read(0x0F) == 0x1F);

  r.antic.request_reset_nmi();
  for (int i = 0; i < 114 * 248 + 10; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    r.antic.advance(r.gtia);
  }
  CHECK(r.antic.take_nmi());
  // the vertical blank's bit $40 and the reset key's $20, above the $1F that always reads
  CHECK(r.antic.read(0x0F) == 0x7F);
}

TEST_CASE("ANTIC: vertical blank NMI uses the D40E enable and D40F status", "[antic]") {
  Rig r;
  r.antic.write(0x0E, 0xC0, r.gtia);
  for (int i = 0; i < 114 * 248 + 7; ++i) {
    (void)r.antic.step(r.bus, r.gtia);
    r.antic.advance(r.gtia);
  }

  (void)r.antic.step(r.bus, r.gtia);
  r.antic.advance(r.gtia);
  (void)r.antic.step(r.bus, r.gtia);
  // NMIEN bit $40 is the vertical blank enable, so cycle 8 takes it.
  CHECK(r.antic.take_nmi());
  CHECK((r.antic.read(0x0F) & 0x40) != 0);
}

TEST_CASE("ANTIC: state round trip continues at the same beam position", "[antic]") {
  Rig original;
  for (int i = 0; i < 114 * 40 + 20; ++i) {
    (void)original.antic.step(original.bus, original.gtia);
    original.antic.advance(original.gtia);
  }
  original.antic.write(0x02, 0x34, original.gtia);
  original.antic.write(0x03, 0x12, original.gtia);
  original.antic.write(0x0A, 0, original.gtia);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  original.antic.sync_state(writer);

  Rig restored;
  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.antic.sync_state(reader);

  for (int i = 0; i < 230; ++i) {
    (void)original.antic.step(original.bus, original.gtia);
    (void)restored.antic.step(restored.bus, restored.gtia);
    original.antic.advance(original.gtia);
    restored.antic.advance(restored.gtia);
  }

  CHECK(restored.antic.x() == original.antic.x());
  CHECK(restored.antic.y() == original.antic.y());
  CHECK(restored.antic.dlist() == original.antic.dlist());
  CHECK(restored.antic.read(0x0F) == original.antic.read(0x0F));
  CHECK(restored.antic.wsync_releasing() == original.antic.wsync_releasing());
}
