// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tandy GIME on its own: the MMU, the registers, the interrupts and timer, the SAM-compatible half, and the
// lines the video modes make.

#include "devices/video/gime/gime.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using namespace vitrine;
using namespace vitrine::devices;

// A GIME on a 128K machine with a 32K ROM and no cartridge, its clock the caller's.
class Rig {
public:
  explicit Rig(std::size_t ram_size = 128 * 1024) : ram_(ram_size, 0), rom_(0x8000, 0xFF) {
    gime_.connect(ram_.data(), ram_.size(), rom_.data(), nullptr, 0);
    gime_.reset(0);
  }

  [[nodiscard]] Gime& gime() { return gime_; }
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::vector<std::uint8_t>& rom() { return rom_; }

  // The machine's own loop: every event up to `ticks` from now.
  void run(std::int64_t ticks) {
    const std::int64_t target = now_ + ticks;
    while (gime_.next_event() <= target) {
      gime_.run_event(gime_.next_event());
    }
    now_ = target;
  }
  void run_frame() { run(static_cast<std::int64_t>(gime_.frame_ticks())); }
  [[nodiscard]] std::int64_t now() const { return now_; }

  // What a CPU cycle would do: the SAM-compatible registers at &FFC0-&FFDF go in through mem_cycle().
  void write(std::uint16_t address, std::uint8_t value) {
    (void)gime_.mem_cycle(false, address);
    if (address < 0xFF00) {
      if (std::uint8_t* p = gime_.write_pointer(address)) {
        *p = value;
      }
    } else if (address >= 0xFF90 && address < 0xFFE0) {
      gime_.write(address - 0xFF90, value, now_);
    }
  }
  [[nodiscard]] std::uint8_t read(std::uint8_t offset) {
    (void)gime_.mem_cycle(true, static_cast<std::uint16_t>(0xFF90 + offset));
    return gime_.read(offset, 0x00);
  }
  [[nodiscard]] std::uint8_t colour(int x, int y) const {
    return gime_.colours()[static_cast<std::size_t>(y) * Gime::kPictureWidth + static_cast<std::size_t>(x)];
  }

private:
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  Gime gime_{false};
  std::int64_t now_ = 0;
};

TEST_CASE("GIME: the MMU maps the eight 8K windows", "[gime]") {
  Rig rig;
  // MMUEN (bit 6) on, task set 0
  rig.write(0xFF90, 0x40);
  for (int window = 0; window < 8; ++window) {
    rig.write(static_cast<std::uint16_t>(0xFFA0 + window), static_cast<std::uint8_t>(window));
  }
  rig.ram()[0x0123] = 0xA5;
  const std::uint8_t* p = rig.gime().read_pointer(0x0123);
  REQUIRE(p != nullptr);
  CHECK(*p == 0xA5);
  // window 1 maps block 1, 8K on
  CHECK(rig.gime().read_pointer(0x2123) == rig.ram().data() + 0x2123);
  // window 3 maps block 3 (8K on)
  rig.write(0xFFA3, 3);
  CHECK(rig.gime().read_pointer(0x6123) == rig.ram().data() + 0x6123);
  // the second task set (TR, &FF91 bit 0): window 3 then maps block 9
  rig.write(0xFFAB, 9);
  rig.write(0xFF91, 0x01);
  CHECK(rig.gime().read_pointer(0x6123) == rig.ram().data() + 9 * 0x2000 + 0x123);
  // the MMU off again: the last eight blocks are ROM, so the windows read the ROM
  rig.write(0xFF90, 0x00);
  CHECK(rig.gime().read_pointer(0x8123) == rig.rom().data() + 0x0123);
}

TEST_CASE("GIME: MC3 makes the last page of &FE00 constant RAM", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x40 | 0x08);
  // with MC3 set the page is the last page of the last block: RAM, whatever the MMU says
  CHECK(rig.gime().read_pointer(0xFE00) == rig.ram().data() + ((63 * 0x2000 + 0x1E00) & (rig.ram().size() - 1)));
  // with MC3 clear it is the last page of the seventh window's block (block 3 here)
  rig.write(0xFFA7, 3);
  rig.write(0xFF90, 0x40);
  CHECK(rig.gime().read_pointer(0xFE00) == rig.ram().data() + 3 * 0x2000 + 0x1E00);
}

TEST_CASE("GIME: a native text mode draws its characters", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x40);  // the MMU on
  rig.write(0xFF9D, 0x00);        // the screen starts at &0000
  rig.write(0xFF9E, 0x00);
  rig.write(0xFF98, 0x00);        // text, one line a row
  rig.write(0xFF99, 0x14);        // 80 columns, no attributes (wide: 640 pixels)
  rig.write(0xFFB1, 0x3F);      // the text's foreground: white
  rig.write(0xFFB0, 0x00);      // its background: black
  for (int i = 0; i < 80; ++i) {
    rig.ram()[static_cast<std::size_t>(i)] = 0x20;
  }
  rig.ram()[0] = 0x41;  // 'A'
  rig.run_frame();
  // the body's first line is picture row 24; the first glyph row of 'A' lights its fourth pixel
  CHECK(rig.colour(Gime::kWideBorder + 3, 24) == 0x3F);
  CHECK(rig.colour(Gime::kWideBorder + 0, 24) == 0x00);
  // a border line is the border register's colour (black after a reset)
  CHECK(rig.colour(0, 0) == 0x00);
  rig.write(0xFF9A, 0x12);
  rig.run_frame();
  CHECK(rig.colour(0, 0) == 0x12);
}

TEST_CASE("GIME: only characters with the attribute are underlined", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x40);
  rig.write(0xFF9D, 0x00);
  rig.write(0xFF9E, 0x00);
  rig.write(0xFF98, 0x03); // text, eight lines a row
  rig.write(0xFFB0, 0x00);
  rig.write(0xFFB1, 0x3F);
  rig.write(0xFFB8, 0x3F); // the first ink of the attributes
  constexpr std::uint8_t kUnderline = 0x40;
  for (std::size_t i = 0; i < 160; i += 2) {
    rig.ram()[i] = 0x20;
    rig.ram()[i + 1] = 0x00;
  }
  rig.ram()[1] = kUnderline;
  constexpr int kLastLine = 24 + 7;
  rig.write(0xFF99, 0x15); // 80 columns with attributes
  rig.run_frame();
  CHECK(rig.colour(Gime::kWideBorder, kLastLine) == 0x3F);
  CHECK(rig.colour(Gime::kWideBorder, kLastLine - 1) == 0x00);
  CHECK(rig.colour(Gime::kWideBorder + 8, kLastLine) == 0x00);
  // Without attributes nothing is.
  std::fill_n(rig.ram().begin(), 160, std::uint8_t{0x20});
  rig.write(0xFF99, 0x14);
  rig.run_frame();
  CHECK(rig.colour(Gime::kWideBorder, kLastLine) == 0x00);
}

TEST_CASE("GIME: a native graphics mode draws its palette's colours", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x40);
  rig.write(0xFF9D, 0x00);
  rig.write(0xFF9E, 0x00);
  rig.write(0xFF98, 0x80);  // graphics, one line a row
  rig.write(0xFF99, 0x0A);  // 32 bytes a row, four bits a pixel: 16 colours, 320 pixels
  rig.write(0xFFBA, 0x3F);
  rig.ram()[0] = 0xA0;  // pixels 10 then 0
  rig.run_frame();
  CHECK(rig.colour(Gime::kNarrowBorder, 24) == 0x3F);
  CHECK(rig.colour(Gime::kNarrowBorder + 8, 24) == 0x00);
  CHECK(rig.colour(Gime::kNarrowBorder + 7, 24) == 0x3F);
}

TEST_CASE("GIME: the VDG-compatible modes draw the MC6847's text and border", "[gime]") {
  Rig rig;
  // the CoCo 1/2's video (COCO, &FF90 bit 7) and the SAM's display address at &0400
  rig.write(0xFF90, 0x40 | 0x80);
  // the SAM's F is written a bit at a time: the even address clears the bit, the odd one sets it (&FFC6/7 = bit 9,
  // &FFC8/9 = bit 10, ... &FFD2/3 = bit 15)
  for (int bit = 9; bit <= 15; ++bit) {
    rig.write(static_cast<std::uint16_t>(0xFFC6 + (bit - 9) * 2), 0x00);
  }
  rig.write(0xFFC7, 0x00);  // F bit 9: a display base of &0200
  rig.gime().set_vdg_mode(0x00);  // alpha, CSS 0
  // the CoCo 3 takes the VDG's text colours from palette registers 12 (unlit) and 13 (lit), set as the ROM does
  rig.write(0xFFBC, 0x00);  // black
  rig.write(0xFFBD, 0x12);  // green
  for (int i = 0; i < 32; ++i) {
    rig.ram()[static_cast<std::size_t>(0x0200 + i)] = 0x20;  // VDG code &20: a space, INV low
  }
  rig.ram()[0x0200] = 0x41;  // 'A' with bit 6 set: INV high, as BASIC writes its text
  rig.run_frame();
  // the legacy font's first glyph row sits three lines into the 12-line cell
  {
    std::string dump;
    for (int y = 24; y < 32; ++y) {
      for (int x = Gime::kNarrowBorder; x < Gime::kNarrowBorder + 20; ++x) {
        dump += static_cast<char>('0' + rig.colour(x, y));
      }
      dump += '\n';
    }
    INFO(dump);
    // the inverted 'A': its cell's left column (never part of a glyph) lit, green
    CHECK(rig.colour(Gime::kNarrowBorder, 24 + 3) == 0x12);
    // the space beside it, not inverted: unlit, black
    CHECK(rig.colour(Gime::kNarrowBorder + 16 + 2, 24 + 3) == 0x00);
  }
  // the border of alpha video is black
  CHECK(rig.colour(0, 24) == 0x00);
}

TEST_CASE("GIME: the timer counts at its two rates and interrupts", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x20);  // IEN: the GIME's IRQ reaches the 6809
  rig.write(0xFF92, 0x00);
  rig.write(0xFF94, 0x00);
  rig.write(0xFF95, 0x10);       // a reload of 16, plus two: 18 counts of 63.5 us
  rig.write(0xFF94, 0x00);       // writing the high nibble starts it
  rig.write(0xFF92, 0x20);       // TMR's IRQ enabled
  CHECK_FALSE(rig.gime().irq());
  rig.run(912 * 17);
  CHECK_FALSE(rig.gime().irq());
  rig.run(912 * 2);
  CHECK(rig.gime().irq());
  CHECK((rig.read(0x02) & 0x20) != 0);  // the pending flag reads back
  CHECK_FALSE(rig.gime().irq());        // and reading acknowledges it
}

TEST_CASE("GIME: the SAM's registers set the CPU's rate", "[gime]") {
  Rig rig;
  // R = 2 (&FFD8/9): every cycle fast, eight ticks, after the one that changes the rate
  rig.write(0xFFD9, 0x01);
  CHECK(rig.gime().mem_cycle(true, 0x0100) == 15);
  CHECK(rig.gime().mem_cycle(true, 0x0100) == 8);
  // R = 0 again: slow, sixteen ticks, after the interleave's extra cycle
  rig.write(0xFFD8, 0x00);
  CHECK(rig.gime().mem_cycle(true, 0x0100) >= 16);
  CHECK(rig.gime().mem_cycle(true, 0x0100) == 16);
}

TEST_CASE("GIME: a frame is 263 lines with one field sync", "[gime]") {
  Rig rig;
  CHECK(rig.gime().frame_ticks() == 912 * 263);
  int line_starts = 0;
  int syncs = 0;
  while (true) {
    const std::int64_t at = rig.gime().next_event();
    if (at >= 912 * 263) {
      break;
    }
    const auto event = rig.gime().run_event(at);
    if (event == Gime::Event::LineStart) {
      ++line_starts;
    }
    if (event == Gime::Event::FieldSync) {
      ++syncs;
    }
  }
  // the frame's first line is the field sync's; the 262 after it are plain line starts
  CHECK(syncs == 1);
  CHECK(line_starts == 262);
}

TEST_CASE("GIME: the state round-trips", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x40);
  rig.write(0xFFA0, 5);
  rig.write(0xFFB0, 0x2A);
  std::vector<std::byte> saved;
  {
    auto ar = emu::StateArchive::writer(saved);
    rig.gime().sync_state(ar);
  }
  rig.write(0xFFA0, 9);
  rig.write(0xFFB0, 0x00);
  {
    auto ar = emu::StateArchive::reader(saved);
    rig.gime().sync_state(ar);
  }
  CHECK(rig.read(0x10) == 5);
  CHECK(rig.read(0x20) == 0x2A);
}

TEST_CASE("GIME: the fast timer reload has a four-tick count period", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x20); // IEN enables IRQ delivery
  rig.write(0xFF91, 0x20); // TINS selects the 279 ns rate
  rig.write(0xFF94, 0x00);
  rig.write(0xFF95, 0x01); // reload 1, plus 2 revision allowance
  rig.write(0xFF94, 0x00); // writing the high nibble starts 3 counts
  rig.write(0xFF92, 0x20);

  rig.run(11);
  CHECK_FALSE(rig.gime().irq());
  rig.run(1);
  CHECK(rig.gime().irq());
  CHECK((rig.read(0x02) & 0x20) != 0);
  CHECK_FALSE(rig.gime().irq());
}

TEST_CASE("GIME: the horizontal border pulse reaches IRQ and FIRQ", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x30); // IEN and FEN
  rig.write(0xFF92, 0x10);
  rig.write(0xFF93, 0x10);

  rig.run(Gime::kHsRiseOffset);

  CHECK(rig.gime().irq());
  CHECK(rig.gime().firq());
  CHECK((rig.read(0x02) & 0x10) != 0);
  CHECK((rig.read(0x03) & 0x10) != 0);
  CHECK_FALSE(rig.gime().irq());
  CHECK_FALSE(rig.gime().firq());
}

TEST_CASE("GIME: the vertical border edge latches after the rising edge", "[gime]") {
  Rig rig;
  rig.write(0xFF90, 0x20);
  rig.write(0xFF92, 0x08);

  rig.run(912 * Gime::kFieldSyncLine);

  CHECK(rig.gime().irq());
  CHECK((rig.read(0x02) & 0x08) != 0);
  CHECK_FALSE(rig.gime().irq());
}

TEST_CASE("GIME: a timer savestate resumes at the same count", "[gime]") {
  Rig first;
  first.write(0xFF90, 0x20);
  first.write(0xFF91, 0x20);
  first.write(0xFF94, 0x00);
  first.write(0xFF95, 0x01);
  first.write(0xFF94, 0x00);
  first.write(0xFF92, 0x20);
  first.run(6);

  std::vector<std::byte> saved;
  {
    auto ar = emu::StateArchive::writer(saved);
    first.gime().sync_state(ar);
  }

  Rig second;
  second.write(0xFF90, 0x20);
  second.write(0xFF91, 0x20);
  second.write(0xFF94, 0x00);
  second.write(0xFF95, 0x01);
  second.write(0xFF94, 0x00);
  second.write(0xFF92, 0x20);
  second.run(6);
  {
    auto ar = emu::StateArchive::reader(saved);
    second.gime().sync_state(ar);
  }

  first.run(6);
  second.run(6);
  CHECK(first.gime().irq());
  CHECK(second.gime().irq());
  CHECK(first.gime().scanline() == second.gime().scanline());
}

} // namespace
