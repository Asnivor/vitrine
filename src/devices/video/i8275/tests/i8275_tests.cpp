// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Intel 8275 CRT controller: its registers and commands, geometry, row-buffer DMA, character and
// attribute drawing, status flags, and the state round-trip.

#include "devices/video/i8275/i8275.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::I8275;
using vitrine::devices::I8275Host;

struct Drawn {
  int x = 0, y = 0, line_count = 0, char_code = 0, attr_code = 0;
};

struct Host final : I8275Host {
  bool drq = false;
  bool irq = false;
  std::vector<Drawn> drawn;

  void crtc_drq(bool asserted) override { drq = asserted; }
  void crtc_irq(bool asserted) override { irq = asserted; }
  void crtc_draw_character(int x, int y, int line_count, int char_code, int attr_code) override {
    drawn.push_back({x, y, line_count, char_code, attr_code});
  }
};

// A 4-column, 2-row, 1-scanline-per-row display (6 character clocks a line, 3 lines a frame).
void small_display(I8275& crtc) {
  crtc.write(0, 3); // SCN1: 4 characters a row
  crtc.write(0, 1); // SCN2: 2 rows, 1 VRTC row
  crtc.write(0, 0); // SCN3: 1 scanline a row, no underline
  crtc.write(0, 0); // SCN4: 2 HRTC characters
  crtc.write(1, 0x20); // Start Display, DMA burst 1, no space
}

} // namespace

TEST_CASE("8275: registers, commands and geometry", "[i8275]") {
  Host host;
  I8275 crtc(host);
  // reset starts with one character a row, one row, one scanline, two HRTC characters
  CHECK(crtc.characters_per_row() == 1);
  CHECK(crtc.character_rows_per_frame() == 1);
  CHECK(crtc.scanlines_per_row() == 1);
  CHECK(crtc.hrtc_count() == 2);

  crtc.write(0, 0x3F); // 64 characters a row
  crtc.write(0, 0xDA); // 27 rows (0x1A + 1), 4 VRTC rows (3 + 1)
  crtc.write(0, 0x09); // 10 scanlines a row
  crtc.write(0, 0x0A); // 22 HRTC characters ((10 + 1) * 2)
  CHECK(crtc.characters_per_row() == 64);
  CHECK(crtc.character_rows_per_frame() == 27);
  CHECK(crtc.vrtc_row_count() == 4);
  CHECK(crtc.scanlines_per_row() == 10);
  CHECK(crtc.hrtc_count() == 22);
  CHECK(crtc.columns_total() == 86);
  CHECK(crtc.lines_total() == 310);
  CHECK(crtc.active_width() == 384);
  CHECK(crtc.active_height() == 270);
  CHECK(crtc.total_width() == 516);
  CHECK(crtc.total_height() == 310);

  // Start Display: 0x20 | DMA (burst count 2, space 0)
  crtc.write(1, 0x21);
  CHECK(crtc.param(8) == 0x21);
  CHECK((crtc.status() & 0x44) == 0x44); // IE and VE
  CHECK(crtc.dma_burst_count() == 2);
  CHECK(crtc.dma_burst_space() == 0);

  // Reading status clears its low flags; reading parameters advances the index and sets IC after
  // the end of the selected group.
  crtc.write(1, 0x60); // Read Light Pen: parameters 6 and 7
  (void)crtc.read(0);
  (void)crtc.read(0);
  CHECK((crtc.status() & 0x08) != 0); // IC: past the end of the two
  CHECK((crtc.read(1) & 0x08) != 0);
  CHECK((crtc.status() & 0x08) == 0);

  // Reset command leaves the parameters but disables the display and interrupts.
  crtc.write(1, 0x00);
  CHECK((crtc.status() & 0x44) == 0);
  CHECK(crtc.read(0) == 0x3F);
  CHECK(crtc.read(0) == 0xDA);
  CHECK(crtc.read(0) == 0x09);
  CHECK(crtc.read(0) == 0x0A);
}

TEST_CASE("8275: no data is asked for before Start Display, nor after Reset", "[i8275]") {
  constexpr int kFrames = 18 * 5;
  Host host;
  I8275 crtc(host);
  crtc.run_to(kFrames);
  CHECK_FALSE(host.drq);
  small_display(crtc);
  bool asked = false;
  for (int clock = kFrames; clock < 2 * kFrames; ++clock) {
    crtc.run_to(clock);
    asked = asked || host.drq;
  }
  CHECK(asked);
  crtc.write(1, 0x00); // Reset
  CHECK_FALSE(host.drq);
  crtc.run_to(3 * kFrames);
  CHECK_FALSE(host.drq);
}

TEST_CASE("8275: row-buffer DMA, display characters and status", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);

  // Nothing is asked for in the frame in which the display starts, nor missed.
  crtc.run_to(11);
  CHECK_FALSE(host.drq);
  crtc.run_to(12);
  CHECK((crtc.status() & 0x02) == 0); // DU
  CHECK(crtc.scanline() == 0);
  CHECK(host.drq); // VRTC's DMA preload for row 0

  // The DMA controller answers with four characters.
  crtc.dack_write('A');
  CHECK(host.drq);
  crtc.dack_write('B');
  crtc.dack_write('C');
  CHECK(host.drq);
  crtc.dack_write('D');
  CHECK_FALSE(host.drq);

  // Cursor at column 0 row 0, reversed video (format 0).
  crtc.write(1, 0x80); // Load Cursor
  crtc.write(0, 0);    // CUR_COL
  crtc.write(0, 0);    // CUR_ROW

  // The next scanline tick draws row 0 from the preloaded buffer and starts row 1's DMA.
  host.drawn.clear();
  crtc.run_to(18);
  REQUIRE(host.drawn.size() == 4);
  CHECK(host.drawn[0].y == 0);
  CHECK(host.drawn[0].char_code == 'A');
  CHECK(host.drawn[1].char_code == 'B');
  CHECK(host.drawn[2].char_code == 'C');
  CHECK(host.drawn[3].char_code == 'D');
  CHECK((host.drawn[0].attr_code & 0x10) != 0); // RVV toggled by the cursor
  CHECK(host.drawn[1].attr_code == 0);
  CHECK(host.drq);

  // The interrupt is raised at the last display row's start with IE set.
  CHECK(host.irq);
  CHECK((crtc.read(1) & 0x20) != 0); // IR
  CHECK_FALSE(host.irq);
  CHECK((crtc.status() & 0x20) == 0);

  // Row 1's buffer fetches its own characters.
  crtc.dack_write('E');
  crtc.dack_write('F');
  crtc.dack_write('G');
  crtc.dack_write('H');
  host.drawn.clear();
  crtc.run_to(24);
  REQUIRE(host.drawn.size() == 4);
  CHECK(host.drawn[0].y == 1);
  CHECK(host.drawn[0].char_code == 'E');
  CHECK(host.drawn[0].attr_code == 0);
  CHECK(host.drawn[1].char_code == 'F');
}

TEST_CASE("8275: state round-trips", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);
  crtc.run_to(12);
  crtc.dack_write('A');
  crtc.dack_write('B');
  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    crtc.sync_state(writer);
  }
  Host other_host;
  I8275 copy(other_host);
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    copy.sync_state(reader);
    reader.finish();
  }
  CHECK(copy.time() == crtc.time());
  CHECK(copy.scanline() == crtc.scanline());
  CHECK(copy.line_position() == crtc.line_position());
  CHECK(copy.status() == crtc.status());
  CHECK(copy.drq() == crtc.drq());
  CHECK(copy.characters_per_row() == crtc.characters_per_row());
  CHECK(copy.row_character(1, 0) == 'A');
  CHECK(copy.row_character(1, 1) == 'B');
}

TEST_CASE("8275: reset status and light pen registers", "[i8275]") {
  Host host;
  I8275 crtc(host);
  CHECK(crtc.status() == 0);

  crtc.set_light_pen(true);
  CHECK((crtc.status() & 0x10) != 0); // LP
  crtc.write(1, 0x60);                // Read Light Pen
  CHECK(crtc.read(1) == 0x10);
  CHECK(crtc.read(0) == 0);
  CHECK(crtc.read(0) == 0);
  CHECK((crtc.status() & 0x08) != 0); // IC after the selected pair
  CHECK((crtc.read(1) & 0x08) != 0);
  CHECK((crtc.status() & 0x08) == 0);
}

TEST_CASE("8275: interrupt is raised once until status is read", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);
  crtc.write(1, 0xA0); // Enable Interrupt
  crtc.run_to(18);

  CHECK(host.irq);
  CHECK((crtc.status() & 0x20) != 0); // IR
  CHECK((crtc.read(1) & 0x20) != 0);
  CHECK_FALSE(host.irq);
  CHECK((crtc.status() & 0x20) == 0);
  crtc.run_to(24);
  CHECK(host.irq);
}

TEST_CASE("8275: DMA burst waits for two characters", "[i8275]") {
  Host host;
  I8275 crtc(host);
  crtc.write(0, 3);
  crtc.write(0, 1);
  crtc.write(0, 0);
  crtc.write(0, 0);
  crtc.write(1, 0x21); // Start, burst 2
  crtc.run_to(12);

  REQUIRE(host.drq);
  crtc.dack_write('A');
  CHECK(host.drq);
  crtc.dack_write('B');
  CHECK(host.drq);
  crtc.dack_write('C');
  CHECK(host.drq);
  crtc.dack_write('D');
  CHECK_FALSE(host.drq);
  CHECK(crtc.dma_burst_count() == 2);
  CHECK(crtc.dma_burst_space() == 0);
}

TEST_CASE("8275: cursor reverses only at its loaded column", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);
  crtc.run_to(12);
  for (const char character : {'A', 'B', 'C', 'D'}) {
    crtc.dack_write(static_cast<std::uint8_t>(character));
  }
  crtc.write(1, 0x80);
  crtc.write(0, 1);
  crtc.write(0, 0);

  host.drawn.clear();
  crtc.run_to(18);
  REQUIRE(host.drawn.size() == 4);
  CHECK((host.drawn[0].attr_code & 0x10) == 0);
  CHECK((host.drawn[1].attr_code & 0x10) != 0);
  CHECK((host.drawn[2].attr_code & 0x10) == 0);
  CHECK((host.drawn[3].attr_code & 0x10) == 0);
}

TEST_CASE("8275: missed row DMA sets the data underrun flag", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);
  crtc.run_to(18);

  CHECK((crtc.status() & 0x02) != 0); // DU
  CHECK_FALSE(host.drq);
  CHECK((crtc.read(1) & 0x02) != 0);
  CHECK((crtc.status() & 0x02) == 0);
}

TEST_CASE("8275: state resumes DMA and drawing alike", "[i8275]") {
  Host host;
  I8275 crtc(host);
  small_display(crtc);
  crtc.run_to(12);
  crtc.dack_write('A');
  crtc.dack_write('B');

  std::vector<std::byte> bytes;
  {
    auto writer = vitrine::emu::StateArchive::writer(bytes);
    crtc.sync_state(writer);
  }
  Host other_host;
  I8275 copy(other_host);
  {
    auto reader = vitrine::emu::StateArchive::reader(bytes);
    copy.sync_state(reader);
    reader.finish();
  }

  crtc.dack_write('C');
  crtc.dack_write('D');
  copy.dack_write('C');
  copy.dack_write('D');
  host.drawn.clear();
  other_host.drawn.clear();
  crtc.run_to(18);
  copy.run_to(18);

  REQUIRE(host.drawn.size() == 4);
  REQUIRE(other_host.drawn.size() == 4);
  for (std::size_t i = 0; i < host.drawn.size(); ++i) {
    CHECK(host.drawn[i].char_code == other_host.drawn[i].char_code);
    CHECK(host.drawn[i].attr_code == other_host.drawn[i].attr_code);
    CHECK(host.drawn[i].y == other_host.drawn[i].y);
  }
  CHECK(host.drawn[0].char_code == 'A');
  CHECK(host.drawn[3].char_code == 'D');
  CHECK(copy.status() == crtc.status());
  CHECK(copy.drq() == crtc.drq());
  CHECK(copy.irq() == crtc.irq());
}
