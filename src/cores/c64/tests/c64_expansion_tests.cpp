// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The memory expansions on their own: the GeoRAM's window and page registers, and the REU's registers and DMA on a
// bus built here (the timing against a real C64 is VICE's REU test programs' part: docs/c64-testprogs.md).

#include "cores/c64/georam.h"
#include "cores/c64/reu.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace {

using namespace vitrine::cores::c64;

struct Bus {
  std::array<std::uint8_t, 0x10000> mem{};
  int reads = 0, writes = 0;
  std::uint8_t dma_read(std::uint16_t a, bool = false) {
    ++reads;
    return mem[a];
  }
  [[nodiscard]] std::uint8_t dma_peek(std::uint16_t a) const { return mem[a]; }
  void dma_write(std::uint16_t a, std::uint8_t v) {
    ++writes;
    mem[a] = v;
  }
};

void set_transfer(Reu& r, std::uint16_t c64, unsigned reu, std::uint16_t length) {
  r.write(0x02, static_cast<std::uint8_t>(c64 & 0xFF));
  r.write(0x03, static_cast<std::uint8_t>(c64 >> 8));
  r.write(0x04, static_cast<std::uint8_t>(reu & 0xFF));
  r.write(0x05, static_cast<std::uint8_t>((reu >> 8) & 0xFF));
  r.write(0x06, static_cast<std::uint8_t>(reu >> 16));
  r.write(0x07, static_cast<std::uint8_t>(length & 0xFF));
  r.write(0x08, static_cast<std::uint8_t>(length >> 8));
}

// Cycles until the REU lets the CPU go, `ba` low in the cycles listed.
int run(Reu& r, Bus& bus, std::initializer_list<int> ba_low_cycles = {}) {
  int n = 0;
  while (r.holding() && n < 100000) {
    bool ba = false;
    for (int c : ba_low_cycles) {
      ba = ba || c == n;
    }
    r.cycle(bus, ba, ba);
    ++n;
  }
  return n;
}

} // namespace

TEST_CASE("C64 GeoRAM: the window shows the page the registers pick", "[c64][georam]") {
  GeoRam g(512);
  g.write_register(0xDFFE, 5);  // page 5
  g.write_register(0xDFFF, 3);  // of block 3
  g.write(0x10, 0xA5);
  CHECK(g.ram()[3 * 16384 + 5 * 256 + 0x10] == 0xA5);
  g.write_register(0xDFFE, 6);
  CHECK(g.read(0x10) != 0xA5);
  g.write_register(0xDF80, 5);  // the registers repeat from $DF80
  CHECK(g.read(0x10) == 0xA5);
  g.write_register(0xDFFF, 3 + 32);  // a 512K unit has 32 blocks: the block wraps
  CHECK(g.read(0x10) == 0xA5);
  g.write_register(0xDFFE, 5 + 64);  // and the page at 64
  CHECK(g.read(0x10) == 0xA5);
  g.reset();
  g.write(0, 0x11);
  CHECK(g.ram()[0] == 0x11);
}

TEST_CASE("C64 REU: a transfer each way, a byte a cycle, held by BA", "[c64][reu]") {
  Reu r(512);
  Bus bus;
  for (int i = 0; i < 16; ++i) {
    bus.mem[0x2000 + i] = static_cast<std::uint8_t>(0x40 + i);
  }
  set_transfer(r, 0x2000, 0x012345, 16);
  r.write(0x01, 0x90);  // execute, C64 -> REU, now
  // 16 bytes, a cycle each, then a cycle with /DMA still held
  CHECK(run(r, bus) == 1 + 16);
  CHECK(r.ram()[0x012345] == 0x40);
  CHECK(r.ram()[0x012345 + 15] == 0x4F);
  CHECK(r.read(0x00) == 0x50);  // end of block (and the 256K-chip bit); cleared by the read
  CHECK((r.read(0x00) & 0x40) == 0);
  CHECK(r.peek(0x07) == 1);  // the length left: 1 at the end
  CHECK(r.peek(0x01) == 0x10);  // execute clear, the $FF00 trigger off

  // back to $3000, with BA low for 5 cycles: the writes wait (but for BA's first cycle, straight after a write)
  set_transfer(r, 0x3000, 0x012345, 16);
  r.write(0x01, 0x91);
  bus.writes = 0;
  CHECK(run(r, bus, {4, 5, 6, 7, 8}) == 1 + 16 + 4);
  CHECK(bus.writes == 16);
  CHECK(bus.mem[0x3000] == 0x40);
  CHECK(bus.mem[0x300F] == 0x4F);
}

TEST_CASE("C64 REU: the $FF00 trigger, and a verify's error", "[c64][reu]") {
  Reu r(256);
  Bus bus;
  set_transfer(r, 0x2000, 0, 4);
  r.write(0x01, 0x80);  // armed for $FF00
  CHECK_FALSE(r.holding());
  r.write(0x01, 0x00);  // disarmed: a command without execute
  r.ff00_written();
  CHECK_FALSE(r.holding());
  r.write(0x01, 0x80);
  r.ff00_written();
  CHECK(r.holding());
  run(r, bus);
  CHECK((r.read(0x00) & 0x40) != 0);  // (read, so cleared: a verify doesn't clear the status itself)

  // verify: the REU now holds four zeros; a difference at the second byte stops it there
  bus.mem[0x2001] = 0x99;
  set_transfer(r, 0x2000, 0, 4);
  r.write(0x01, 0x93);
  run(r, bus);
  CHECK((r.read(0x00) & 0x60) == 0x20);  // verify error, not end of block
  CHECK(r.peek(0x02) == 0x02);  // stopped past the byte that differed
}
