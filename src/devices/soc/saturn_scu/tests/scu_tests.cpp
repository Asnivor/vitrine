// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/saturn_scu/scu.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <memory>

namespace {

struct Bench {
  std::map<std::uint32_t, std::uint8_t> bytes;
  int level = 0;
  std::uint8_t vector = 0;
  std::unique_ptr<vitrine::devices::SaturnScu<Bench>> scu = std::make_unique<vitrine::devices::SaturnScu<Bench>>(*this);
  std::int64_t clock = 0;

  Bench() { scu->power_on(); }
  std::uint32_t scu_read(std::uint32_t address, int size) {
    std::uint32_t value = 0;
    for (int at = 0; at < size; ++at) {
      value = value << 8 | bytes[address + static_cast<std::uint32_t>(at)];
    }
    return value;
  }
  void scu_write(std::uint32_t address, std::uint32_t value, int size) {
    for (int at = size - 1; at >= 0; --at) {
      bytes[address + static_cast<std::uint32_t>(at)] = static_cast<std::uint8_t>(value);
      value >>= 8;
    }
  }
  void scu_interrupt(int to_level, std::uint8_t to_vector) {
    level = to_level;
    vector = to_vector;
  }
  void set(std::uint32_t offset, std::uint32_t value) { scu->write(offset, value, 0xFFFF'FFFF, clock); }
  void run(std::int64_t clocks) {
    clock += clocks;
    scu->run_to(clock);
  }
};

using Scu = vitrine::devices::SaturnScu<Bench>;

} // namespace

TEST_CASE("Saturn's SCU: an interrupt waits until its mask is taken off", "[saturn_scu]") {
  Bench bench;
  bench.scu->raise(Scu::kVblankIn, 0);
  CHECK(bench.level == 0);
  bench.set(0xA0, 0xBFFE);
  CHECK(bench.level == 15);
  CHECK(bench.vector == 0x40);
  // Once it is taken, all others are shut out until the program opens the mask again.
  bench.scu->acknowledge();
  bench.scu->raise(Scu::kVblankOut, 0);
  CHECK(bench.level == 0);
  bench.set(0xA0, 0);
  CHECK(bench.level == 14);
  CHECK(bench.vector == 0x41);
}

TEST_CASE("Saturn's SCU: the VDP1's registers miss what a transfer writes in a row", "[saturn_scu]") {
  Bench bench;
  for (std::uint32_t at = 0; at < 64; ++at) {
    bench.bytes[0x6000000 + at] = 0x77;
  }
  bench.set(0x0C, 0x101);
  bench.set(0x10, 1);
  bench.set(0x14, 7);
  const auto move = [&bench](std::uint32_t to, std::uint32_t count) {
    bench.set(0x00, 0x6000000);
    bench.set(0x04, to);
    bench.set(0x08, count);
    bench.set(0x10, 0x101);
    bench.run(2000);
  };
  move(0x5CFFFF8, 24); // out of the frame buffer: all of that, then the first register alone
  CHECK(bench.bytes[0x5CFFFFE] == 0x77);
  CHECK(bench.bytes[0x5D00000] == 0x77);
  CHECK(bench.bytes[0x5D00002] == 0);
  CHECK(bench.bytes[0x5D00004] == 0);
  CHECK(bench.bytes[0x5D0000E] == 0);
  move(0x5D00004, 2); // one by itself arrives
  CHECK(bench.bytes[0x5D00004] == 0x77);
}

TEST_CASE("Saturn's SCU: a transfer from work memory to the video chips", "[saturn_scu]") {
  Bench bench;
  for (std::uint32_t at = 0; at < 64; ++at) {
    bench.bytes[0x6000000 + at] = static_cast<std::uint8_t>(at * 5 + 1);
  }
  bench.set(0xA0, 0xBFFF & ~(1U << Scu::kLevel0End));
  bench.set(0x00, 0x6000000);
  bench.set(0x04, 0x5C00000);
  bench.set(0x08, 64);
  bench.set(0x0C, 0x101);
  bench.set(0x14, 7);
  bench.set(0x10, 0x101);
  bench.run(100'000);
  bool same = true;
  for (std::uint32_t at = 0; at < 64; ++at) {
    same = same && bench.bytes[0x5C00000 + at] == bench.bytes[0x6000000 + at];
  }
  CHECK(same);
  CHECK(bench.vector == 0x4B);
}

// The next long word is read while the last is written, a word in a clock: a row of a film goes to the VDP2 in a third
// of a line. The sound's memory is far slower.
TEST_CASE("Saturn's SCU: how long a transfer takes", "[saturn_scu]") {
  const auto clocks = [](std::uint32_t to) {
    Bench bench;
    bench.set(0x00, 0x6000000);
    bench.set(0x04, to);
    bench.set(0x08, 1184);
    bench.set(0x0C, 0x101);
    bench.set(0x14, 7);
    bench.set(0x10, 0x101);
    return bench.scu->busy_until() - bench.clock;
  };
  CHECK(clocks(0x5E00000) == 8 + 592);
  CHECK(clocks(0x5A00000) == 8 + 592 * 13);
}

TEST_CASE("Saturn's SCU: its processor runs a program", "[saturn_scu]") {
  Bench bench;
  bench.set(0x80, 0x8000);      // from its beginning
  bench.set(0x84, 0x8000'0155); // MVI #155h,MC0
  bench.set(0x84, 0x81FF'FFFE); // MVI #-2,MC0
  bench.set(0x84, 0xF000'0000); // END
  bench.set(0x84, 0);
  bench.set(0x80, 0x1'8000);
  bench.run(1000);
  CHECK_FALSE(bench.scu->dsp_running());
  bench.set(0x88, 0);
  CHECK(bench.scu->read(0x8C, bench.clock) == 0x155);
  CHECK(bench.scu->read(0x8C, bench.clock) == 0xFFFF'FFFE);
}
