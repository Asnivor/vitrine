// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The EF9345 video controller on its own: the indirect register port and busy flag, the display modes and
// widths, the 24x40 text and quadrichrome semigraphic characters, the border, 80-column text, and the state.

#include "devices/video/ef9345/ef9345.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace vitrine::devices;
using namespace vitrine::emu;

namespace {

constexpr std::int64_t kClock = 4'000'000;  // the VG-5000's 4 MHz

std::vector<std::uint8_t> blank_charset() { return std::vector<std::uint8_t>(0x2000, 0); }

// Sets a driver register through the offset latch (the low three bits).
void set_register(Ef9345& dev, int r, std::uint8_t value, std::int64_t now) { dev.write(r, value, now); }

// Executes a command by writing R0 with bit 3 of the offset set.
void command(Ef9345& dev, std::uint8_t cmd, std::int64_t now) { dev.write(8, cmd, now); }

// Sets one of the indirect registers (TGS, MAT, PAT, DOR, ROR).
void set_indirect(Ef9345& dev, std::uint8_t cmd, std::uint8_t value, std::int64_t now) {
  set_register(dev, 1, value, now);
  command(dev, cmd, now);
}

void run_frame(Ef9345& dev, std::int64_t now) {
  for (int row = 0; row < 30; ++row) {
    dev.update_scanline(row * 10, now + row * 2667);
  }
}

} // namespace

TEST_CASE("EF9345: registers, the offset latch and the busy flag", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  CHECK(dev.width() == Ef9345::kWidth40);
  CHECK(dev.height() == Ef9345::kMaxHeight);
  CHECK_FALSE(dev.is_ts9347());
  CHECK(dev.palette() == Ef9345::default_palette());

  const std::int64_t now = 1000;
  set_register(dev, 5, 0x12, now);
  CHECK(dev.read(5, now) == 0x12);
  CHECK(dev.read(0x0d, now) == 0x12);  // offset 0x0d: register 5 (low three bits)

  command(dev, 0x90, now);  // NOP: busy for 1000 ns = 4 ticks at 4 MHz
  CHECK(dev.busy());
  CHECK((dev.read(0, now) & 0x80) != 0);
  CHECK((dev.read(8, now + 3) & 0x80) != 0);
  CHECK((dev.read(8, now + 4) & 0x80) == 0);
  CHECK_FALSE(dev.busy());
}

TEST_CASE("EF9345: the status register's vertical sync flag", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  dev.update_scanline(0, now);
  CHECK((dev.status() & 0x04) != 0);
  dev.update_scanline(250, now + 100000);
  CHECK((dev.status() & 0x04) == 0);
}

TEST_CASE("EF9345: 40 and 80 column display modes", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  set_indirect(dev, 0x81, 0xC0, now);  // TGS bits 7-6 = 11: 12x80 mode
  CHECK(dev.width() == Ef9345::kWidth80);
  CHECK(dev.eighty_columns());
  set_indirect(dev, 0x81, 0x00, now);
  CHECK(dev.width() == Ef9345::kWidth40);
  CHECK_FALSE(dev.eighty_columns());

  auto ts_charset = blank_charset();
  Ef9345 ts(ts_charset, kClock, Ef9345::Variant::Ts9347);
  CHECK(ts.is_ts9347());
  set_indirect(ts, 0x81, 0x40, 0);
  CHECK(ts.width() == Ef9345::kWidth80);
}

TEST_CASE("EF9345: 24x40 text, colours and the border", "[ef9345]") {
  auto charset = blank_charset();
  // Character 0x41 (24x40: block row 16, +1) has two ink pixels in its first row and none below.
  const std::uint16_t address = static_cast<std::uint16_t>(((0x41 >> 2) & 0x1f) * 0x40 + (0x41 & 3));
  charset[address] = 0x03;
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  // PAT: top, bottom and lower bulk enabled; MAT: border/background colour 2.
  set_indirect(dev, 0x83, 0x37, now);
  set_indirect(dev, 0x82, 0x02, now);

  // Cell (0, 0): character 0x41, type 0 (ROM charset), background 0, foreground 3.
  dev.poke_video_ram(0, 0x41);
  dev.poke_video_ram(0x0800, 0x00);
  dev.poke_video_ram(0x1000, 0x30);
  run_frame(dev, now);

  // The border row and the left margin are the background colour 2.
  CHECK(dev.row(0)[0] == 2);
  CHECK(dev.row(0)[335] == 2);
  // Text row 0 is drawn at screen row 1 (lines 10-19), column 1 (pixels 8-15).
  CHECK(dev.row(10)[0] == 2);
  CHECK(dev.row(10)[8] == 3);
  CHECK(dev.row(10)[9] == 3);
  CHECK(dev.row(10)[10] == 0);
  CHECK(dev.row(10)[15] == 0);
  CHECK(dev.row(11)[8] == 0);
  // The bottom margin row is the border too.
  CHECK(dev.row(260)[0] == 2);
}

TEST_CASE("EF9345: quadrichrome semigraphic characters", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  set_indirect(dev, 0x83, 0x37, now);
  set_indirect(dev, 0x82, 0x00, now);

  // Cell (0, 0): B has bits 7-6 set (quadrichrome), palette A bits 0-3 select colours 0,1,2,3.
  // C = 1 selects ram_x = 1, ram_y = 0, so the character's 10 rows are read at video RAM 1, 5, ...
  dev.poke_video_ram(0x0000, 0x01);
  dev.poke_video_ram(0x0800, 0xC0);
  dev.poke_video_ram(0x1000, 0x0F);
  for (int row = 0; row < 10; ++row) {
    dev.poke_video_ram(static_cast<std::uint16_t>(1 + 4 * row), 0xE4);
  }
  run_frame(dev, now);

  const std::uint8_t* row = dev.row(10);
  // Each 2-bit pair becomes two pixels: 0,0 1,1 2,2 3,3.
  const std::uint8_t expected[8] = {0, 0, 1, 1, 2, 2, 3, 3};
  for (int i = 0; i < 8; ++i) {
    CHECK(row[8 + i] == expected[i]);
  }
}


TEST_CASE("EF9345: user-defined characters come from video RAM", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  set_indirect(dev, 0x83, 0x37, now);
  set_indirect(dev, 0x82, 0x00, now);
  set_indirect(dev, 0x84, 0x01, now);  // DOR bits 0-2: the RAM character set's base is 0x0800

  // Cell (0, 0): C = 0x04 (address 0x40), B = 0x80 (type 8: the first RAM character set), A = fg 3, bg 0.
  dev.poke_video_ram(0x0000, 0x04);
  dev.poke_video_ram(0x0800, 0x80);
  dev.poke_video_ram(0x1000, 0x30);
  // The glyph's first row, at 0x0800 + 0x40 + 4 * 0, is eight ink pixels; the rest is empty.
  dev.poke_video_ram(0x0840, 0xFF);
  run_frame(dev, now);

  const std::uint8_t* row = dev.row(10);
  for (int x = 8; x < 16; ++x) {
    CHECK(row[x] == 3);
  }
  CHECK(dev.row(11)[8] == 0);
  CHECK(dev.row(10)[7] == 0);
}

TEST_CASE("EF9345: 80-column text", "[ef9345]") {
  auto charset = blank_charset();
  const std::uint16_t address = static_cast<std::uint16_t>(((0x41 >> 2) & 0x1f) * 0x40 + (0x41 & 3));
  charset[address] = 0x01;  // one ink pixel (bit 0) in the first row of the 6-pixel-wide glyph
  Ef9345 dev(charset, kClock);
  const std::int64_t now = 0;
  set_indirect(dev, 0x81, 0xC0, now);  // 12x80 mode
  set_indirect(dev, 0x83, 0x37, now);
  set_indirect(dev, 0x82, 0x02, now);  // background 2
  set_indirect(dev, 0x84, 0x03, now);  // DOR: foreground colour 3 for colour set 0
  dev.poke_video_ram(0, 0x41);
  dev.poke_video_ram(0x0800, 0x00);
  dev.poke_video_ram(0x1000, 0x00);
  run_frame(dev, now);
  REQUIRE(dev.width() == Ef9345::kWidth80);
  const std::uint8_t* row = dev.row(10);
  CHECK(row[0] == 2);  // left margin
  CHECK(row[6] == 3);  // column 1 pixel 0: ink
  CHECK(row[7] == 2);
  CHECK(row[11] == 2);
}

TEST_CASE("EF9345: its state round-trips", "[ef9345]") {
  auto charset = blank_charset();
  const std::uint16_t address = static_cast<std::uint16_t>(((0x41 >> 2) & 0x1f) * 0x40 + (0x41 & 3));
  charset[address] = 0xFF;
  Ef9345 source(charset, kClock);
  const std::int64_t now = 500;
  set_indirect(source, 0x83, 0x37, now);
  set_indirect(source, 0x82, 0x05, now);
  source.poke_video_ram(0, 0x41);
  source.poke_video_ram(0x0800, 0x00);
  source.poke_video_ram(0x1000, 0x30);
  run_frame(source, now);

  std::vector<std::byte> buffer;
  {
    auto ar = StateArchive::writer(buffer);
    source.sync_state(ar);
  }
  Ef9345 target(charset, kClock);
  target.poke_video_ram(0, 0x11);
  {
    auto ar = StateArchive::reader(buffer);
    target.sync_state(ar);
  }
  CHECK(target.width() == source.width());
  CHECK(target.border_colour() == source.border_colour());
  CHECK(target.peek_video_ram(0) == 0x41);
  for (int y = 0; y < 300; ++y) {
    for (int x = 0; x < 336; ++x) {
      if (target.row(y)[x] != source.row(y)[x]) {
        FAIL("pixel differs at " << x << "," << y);
      }
    }
  }
}

TEST_CASE("EF9345: reset clears the state and leaves video RAM intact", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  dev.poke_video_ram(0, 0x55);
  set_register(dev, 5, 0x12, 100);
  set_indirect(dev, 0x82, 0x06, 100);

  dev.reset(200);

  CHECK(dev.peek_video_ram(0) == 0x55);
  CHECK(dev.reg(5) == 0);
  CHECK(dev.status() == 0);
  CHECK(dev.border_colour() == 0);
  CHECK(dev.width() == Ef9345::kWidth40);
  CHECK_FALSE(dev.busy());
}

TEST_CASE("EF9345: power-on fills video RAM before reset", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  dev.poke_video_ram(0, 0xAA);
  dev.poke_video_ram(0x3FFF, 0xCC);

  dev.power_on(100);

  CHECK(dev.peek_video_ram(0) == 0);
  CHECK(dev.peek_video_ram(0x3FFF) == 0);
  CHECK(dev.status() == 0);
}

TEST_CASE("EF9345: RAM write and pointer increment wrap at 40 and 32", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  set_register(dev, 6, 31, 0);
  set_register(dev, 7, 39, 0);
  set_register(dev, 1, 0x5A, 0);

  // OCT with increment writes R1 to R7/R6's address, then wraps R7 x 39 -> 0 and R6 y 31 -> 8.
  command(dev, 0x31, 0);

  CHECK(dev.reg(7) == 0);
  CHECK(dev.reg(6) == 8);
  CHECK((dev.status() & 0x40) != 0);
  CHECK(dev.peek_video_ram(static_cast<std::uint16_t>(39 | (31 << 6))) == 0x5A);
}

TEST_CASE("EF9345: KRL writes alternate pointer halves and increment it", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  set_register(dev, 7, 0, 0);
  set_register(dev, 1, 0xAA, 0);
  set_register(dev, 3, 0x5A, 0);

  command(dev, 0x51, 0); // First character half: R7's high pointer bit is set instead of incrementing.
  CHECK(dev.peek_video_ram(0) == 0xAA);
  CHECK(dev.peek_video_ram(0x1000) == 0x50);
  CHECK(dev.reg(7) == 0x80);

  command(dev, 0x51, 0); // Second half clears bit 7 and increments x from 0 to 1.
  CHECK(dev.reg(7) == 1);
}

TEST_CASE("EF9345: indirect register writes and reads use their own values", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);

  set_indirect(dev, 0x87, 0xA5, 0);
  set_indirect(dev, 0x8F, 0, 0);
  CHECK(dev.read(1, 0) == 0xA5);
}

TEST_CASE("EF9345: line coordinate status bits are set from R5 and R7", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 dev(charset, kClock);
  set_register(dev, 5, 39, 0);
  set_register(dev, 7, 39, 0);

  command(dev, 0x90, 0);

  const std::uint8_t status = dev.read(0, 0);
  CHECK((status & 0x10) != 0); // S4: R5's low six bits equal 39
  CHECK((status & 0x20) != 0); // S5: R7's low six bits equal 39
  CHECK((status & 0x80) != 0); // NOP is still busy
}

TEST_CASE("EF9345: a RAM command busy period resumes alike after a state restore", "[ef9345]") {
  auto charset = blank_charset();
  Ef9345 source(charset, kClock);
  set_register(source, 1, 0x12, 100);
  command(source, 0x00, 100); // 4000 ns = 16 ticks at 4 MHz
  REQUIRE(source.busy());

  std::vector<std::byte> buffer;
  {
    auto archive = StateArchive::writer(buffer);
    source.sync_state(archive);
  }

  Ef9345 target(charset, kClock);
  {
    auto archive = StateArchive::reader(buffer);
    target.sync_state(archive);
  }

  CHECK(source.read(0, 115) == target.read(0, 115));
  CHECK((source.read(0, 115) & 0x80) != 0);
  CHECK(source.read(0, 116) == target.read(0, 116));
  CHECK((source.read(0, 116) & 0x80) == 0);
}
