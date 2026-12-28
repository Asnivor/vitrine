// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SAM (devices/logic/mc6883): the address decode in both map types, the control register, the CPU's cycle
// lengths at each rate, the RAM's row and column, and the video counter.

#include "devices/logic/mc6883/mc6883.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

using vitrine::devices::Mc6883;

namespace {
// a write to the control register's bit: the even address clears it, the odd sets it
void sam_bit(Mc6883& sam, int bit, bool on) { (void)sam.mem_cycle(false, static_cast<std::uint16_t>(0xFFC0 + bit * 2 + (on ? 1 : 0))); }
} // namespace

TEST_CASE("MC6883: the address decode in map type 0 and 1", "[mc6883]") {
  Mc6883 sam;
  const struct {
    std::uint16_t a;
    bool rnw;
    unsigned s;
  } map0[] = {{0x1234, true, 0}, {0x1234, false, 7}, {0x8000, true, 1}, {0xA000, true, 2}, {0xC000, true, 3},
              {0xFEFF, true, 3}, {0xFF00, true, 4}, {0xFF22, true, 5}, {0xFF40, true, 6}, {0xFF60, true, 7},
              {0xFFC0, false, 7}, {0xFFFE, true, 2}};
  for (const auto& c : map0) {
    INFO(std::hex << c.a);
    (void)sam.mem_cycle(c.rnw, c.a);
    CHECK(sam.S == c.s);
    CHECK(sam.decode(c.rnw, c.a) == c.s);
  }
  sam_bit(sam, 15, true);  // TY = 1: 64K of RAM
  CHECK(sam.map_type());
  (void)sam.mem_cycle(true, 0x9000);
  CHECK(sam.S == 0);
  CHECK(sam.nWE);
  (void)sam.mem_cycle(false, 0x9000);
  CHECK(sam.S == 1);  // (a write in the upper 32K still selects the ROM: the RAM takes it too)
  CHECK_FALSE(sam.nWE);
  (void)sam.mem_cycle(true, 0xFF00);
  CHECK(sam.S == 4);
}

TEST_CASE("MC6883: the CPU's cycles at each rate", "[mc6883]") {
  Mc6883 sam;
  CHECK(sam.mem_cycle(true, 0x8000) == 16);  // slow
  CHECK(sam.mem_cycle(true, 0x0000) == 16);
  sam_bit(sam, 11, true);  // R0: the address-dependent rate (POKE 65495,0)
  CHECK(sam.rate() == 1);
  CHECK(sam.mem_cycle(true, 0x8000) == 15);  // ROM fast: slow to fast
  CHECK(sam.mem_cycle(true, 0x8001) == 8);
  CHECK(sam.mem_cycle(true, 0x0000) == 25);  // RAM slow: an odd number of fast cycles put it out of step
  CHECK(sam.mem_cycle(true, 0xFF00) == 16);  // &FF0x is always slow
  CHECK(sam.mem_cycle(true, 0xFF20) == 15);  // the other I/O fast
  CHECK(sam.mem_cycle(true, 0xFF20) == 8);
  CHECK(sam.mem_cycle(true, 0xFF20) == 8);
  CHECK(sam.mem_cycle(true, 0x0000) == 17);  // an even number: still interleaved
  sam_bit(sam, 11, false);
  sam_bit(sam, 12, true);  // R1: everything fast
  (void)sam.mem_cycle(true, 0x0000);
  CHECK(sam.mem_cycle(true, 0x0000) == 8);
}

TEST_CASE("MC6883: the RAM's rows and columns for 64K", "[mc6883]") {
  Mc6883 sam;
  sam_bit(sam, 14, true);  // M1: 64K
  (void)sam.mem_cycle(true, 0x1234);
  CHECK(sam.RAS0);
  CHECK(sam.Zrow == 0x34);
  CHECK(sam.Zcol == 0x12);
  unsigned row = 0, col = 0;
  bool ras1 = true;
  CHECK(sam.ram_address(0x1234, row, col, ras1));
  CHECK(row == 0x34);
  CHECK(col == 0x12);
  CHECK_FALSE(ras1);
  CHECK_FALSE(sam.ram_address(0x8000, row, col, ras1));  // ROM in map type 0
}

TEST_CASE("MC6883: the video counter through a text frame", "[mc6883]") {
  Mc6883 sam;
  // F = &0400 (bit 1 of F: &FFC8/9 is F bit 10), V = 0 (text: 12 lines a row)
  sam_bit(sam, 4, true);
  sam_bit(sam, 14, true);  // 64K: the row is the address's low byte, the column its high
  CHECK(sam.display_base() == 0x0400);
  sam.vdg_fsync(true);
  // each line fetches 32 bytes in two 16-byte goes; the same row's address for 12 lines, then the next row's
  unsigned first_vrow = 0;
  for (int line = 0; line < 13; ++line) {
    int got = sam.vdg_bytes(32);
    const unsigned vrow = sam.Vrow, vcol = sam.Vcol;
    got += sam.vdg_bytes(32 - got);
    CHECK(got == 32);
    sam.vdg_hsync(false);
    sam.vdg_hsync(true);
    if (line == 0) {
      first_vrow = vrow;
      CHECK(vcol == 0x04);
      CHECK(vrow == 0x00);
    } else if (line < 12) {
      CHECK(vrow == first_vrow);
    } else {
      CHECK(vrow == first_vrow + 32);  // the next text row
    }
  }
}

TEST_CASE("MC6883: reset and every control register field", "[mc6883]") {
  Mc6883 sam;
  CHECK(sam.register_value() == 0x0000);
  CHECK(sam.vmode() == 0);
  CHECK(sam.display_base() == 0);
  CHECK(sam.rate() == 0);
  CHECK_FALSE(sam.map_type());

  for (int bit : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}) {
    sam_bit(sam, bit, true);
  }
  CHECK(sam.register_value() == 0xFFFF); // V=7, F=FE00, P=1, R=3, M=3, TY=1

  for (int bit : {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0}) {
    sam_bit(sam, bit, false);
  }
  CHECK(sam.register_value() == 0x0000);
  CHECK(sam.vmode() == 0);
  CHECK(sam.display_base() == 0);
  CHECK(sam.rate() == 0);
  CHECK_FALSE(sam.map_type());
}

TEST_CASE("MC6883 replay matches after a state restore midway through video fetches", "[mc6883][state]") {
  Mc6883 first;
  Mc6883 second;
  sam_bit(first, 4, true);
  sam_bit(first, 14, true);
  sam_bit(second, 4, true);
  sam_bit(second, 14, true);
  first.vdg_fsync(true);
  second.vdg_fsync(true);

  (void)first.vdg_bytes(16);
  (void)second.vdg_bytes(16);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);

  (void)first.vdg_bytes(16);
  (void)second.vdg_bytes(16);
  first.vdg_hsync(false);
  second.vdg_hsync(false);
  first.vdg_hsync(true);
  second.vdg_hsync(true);
  (void)first.vdg_bytes(16);
  (void)second.vdg_bytes(16);

  CHECK(first.register_value() == second.register_value());
  CHECK(first.Vrow == second.Vrow);
  CHECK(first.Vcol == second.Vcol);
  CHECK(first.S == second.S);
  CHECK(first.RAS0 == second.RAS0);
  CHECK(first.RAS1 == second.RAS1);
  CHECK(first.Vrow == 0);
  CHECK(first.Vcol == 0x04);
}
