// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/f018/f018.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

namespace {

using vitrine::devices::F018;

struct Memory {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x20000);
  std::vector<std::uint8_t> io = std::vector<std::uint8_t>(0x1000);
  std::uint8_t dma_read(std::uint32_t address, bool is_io) { return is_io ? io[address & 0xFFF] : ram[address & 0x1FFFF]; }
  void dma_write(std::uint32_t address, bool is_io, std::uint8_t value) {
    (is_io ? io[address & 0xFFF] : ram[address & 0x1FFFF]) = value;
  }
  void put(std::size_t address, std::vector<std::uint8_t> bytes) {
    std::copy(bytes.begin(), bytes.end(), ram.begin() + static_cast<std::ptrdiff_t>(address));
  }
};

// Runs the list at $00400 and says how many cycles it took.
int run(F018& dma, Memory& memory) {
  dma.write(2, 0);
  dma.write(1, 4);
  dma.write(0, 0);
  int cycles = 0;
  while (dma.active() && cycles < 1'000'000) {
    dma.cycle(memory);
    ++cycles;
  }
  return cycles;
}

} // namespace

TEST_CASE("F018: a fill chained to a copy going down", "[c65][f018]") {
  F018 dma;
  dma.reset();
  Memory memory;
  memory.put(0x400, {0x07, 0x10, 0x00, 0x5A, 0, 0, 0x00, 0x10, 0x01, 0, 0,          // fill $11000, 16 of $5A, chain
                     0x00, 0x04, 0x00, 0x03, 0x20, 0x40, 0x13, 0x10, 0x41, 0, 0});  // copy $2003 down to $11013
  memory.put(0x2000, {1, 2, 3, 4});
  CHECK(run(dma, memory) == 11 + 16 + 11 + 8);
  CHECK(memory.ram[0x11000] == 0x5A);
  CHECK(memory.ram[0x1100F] == 0x5A);
  CHECK(memory.ram[0x11010] == 1);
  CHECK(memory.ram[0x11013] == 4);
  CHECK(dma.peek(3) == 0);
}

TEST_CASE("F018B: twelve bytes, its own direction bits and a held I/O address", "[c65][f018]") {
  F018 dma;
  dma.set_revision(F018::Revision::F018B);
  dma.reset();
  Memory memory;
  // copy from $2003 downwards to I/O $D020, held
  memory.put(0x400, {0x10, 0x04, 0x00, 0x03, 0x20, 0x00, 0x20, 0xD0, 0x80, 0x08, 0, 0});
  memory.put(0x2000, {1, 2, 3, 4});
  CHECK(run(dma, memory) == 12 + 8);
  CHECK(memory.io[0x20] == 1);
  CHECK(memory.io[0x21] == 0);
}

TEST_CASE("F018: swap, minterms and a modulo", "[c65][f018]") {
  F018 dma;
  dma.reset();
  Memory memory;
  memory.put(0x400, {0x02, 0x02, 0x00, 0x00, 0x20, 0, 0x00, 0x30, 0, 0, 0});
  memory.put(0x2000, {0x11, 0x22});
  memory.put(0x3000, {0x33, 0x44});
  CHECK(run(dma, memory) == 11 + 8);
  CHECK(memory.ram[0x2001] == 0x44);
  CHECK(memory.ram[0x3000] == 0x11);

  // the source and not the target: minterm 2
  memory.put(0x400, {0x41, 0x01, 0x00, 0x00, 0x20, 0, 0x00, 0x30, 0, 0, 0});
  memory.put(0x2000, {0xF0});
  memory.put(0x3000, {0x3C});
  CHECK(run(dma, memory) == 11 + 3);
  CHECK(memory.ram[0x3000] == 0xC0);

  // three rows of two bytes, every forty
  memory.put(0x400, {0x03, 0x02, 0x03, 0xEE, 0, 0, 0x00, 0x50, 0x20, 38, 0});
  CHECK(run(dma, memory) == 11 + 6);
  CHECK(memory.ram[0x5001] == 0xEE);
  CHECK(memory.ram[0x5002] == 0x00);
  CHECK(memory.ram[0x5028] == 0xEE);
  CHECK(memory.ram[0x5051] == 0xEE);
}

TEST_CASE("F018: an interrupt stops a command that allows it, and the status register resumes it", "[c65][f018]") {
  F018 dma;
  dma.reset();
  Memory memory;
  memory.put(0x400, {0x0B, 0x04, 0x00, 0x77, 0, 0, 0x00, 0x50, 0, 0, 0});
  dma.write(1, 4);
  dma.write(0, 0);
  for (int i = 0; i < 13; ++i) {
    dma.cycle(memory);
  }
  dma.set_interrupt(true);
  CHECK_FALSE(dma.active());
  CHECK(dma.read(3) == 0x80);
  CHECK(dma.active());
  dma.cycle(memory);
  dma.cycle(memory);
  CHECK_FALSE(dma.active());
  CHECK(memory.ram[0x5003] == 0x77);
  CHECK(memory.ram[0x5004] == 0x00);
}
