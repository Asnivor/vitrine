// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/bs_memory/bs_memory.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::BsMemory;

namespace {

constexpr int kHz = 1000;
constexpr int kEraseTime = 300;
constexpr std::uint8_t kReady = 0x80;

struct Bench {
  BsMemory pack{kHz};

  Bench() {
    std::vector<std::uint8_t> image(0x20000, 0xF0);
    image[0x10000] = 0x3C;
    pack.insert(image);
    pack.set_writable(true);
  }
  void write(std::uint32_t address, std::initializer_list<int> values) {
    for (const int value : values) {
      pack.write(address, static_cast<std::uint8_t>(value));
    }
  }
};

} // namespace

TEST_CASE("Satellaview memory pack: what it is, and its memory", "[bs_memory]") {
  Bench bench;
  CHECK(bench.pack.memory().size() == 0x100000);
  CHECK(bench.pack.read(0x10000) == 0x3C);
  CHECK(bench.pack.read(0x110000) == 0x3C); // over and over
  CHECK(bench.pack.read(0x20000) == 0xFF);
  bench.write(0, {0x90});
  CHECK(bench.pack.read(0) == 0xB0);
  CHECK(bench.pack.read(1) == 0xA8);
  bench.write(0, {0x38, 0xD0, 0x72, 0x75});
  CHECK(bench.pack.read(0) == 'M');
  CHECK(bench.pack.read(2) == 'P');
  CHECK(bench.pack.read(6) == 0x1A);
  bench.write(0, {0xFF});
  CHECK(bench.pack.read(0) == 0xF0);
}

TEST_CASE("Satellaview memory pack: writing clears bits, erasing sets them", "[bs_memory]") {
  Bench bench;
  bench.write(0x10000, {0x10, 0x0F});
  CHECK(bench.pack.read(0x10000) == kReady);
  bench.write(0, {0xFF});
  CHECK(bench.pack.read(0x10000) == 0x0C);
  bench.write(0x10000, {0x20, 0xD0});
  bench.pack.run(kEraseTime - 1);
  CHECK(bench.pack.read(0) == 0);
  bench.pack.run(1);
  CHECK(bench.pack.read(0) == kReady);
  bench.write(0, {0xFF});
  CHECK(bench.pack.read(0x10000) == 0xFF);
  CHECK(bench.pack.read(0) == 0xF0);
  bench.write(0, {0xA7, 0xD0});
  bench.pack.run(16 * kEraseTime - 1);
  CHECK(bench.pack.read(0) == 0);
  bench.pack.run(1);
  CHECK(bench.pack.read(0) == kReady);
}

TEST_CASE("Satellaview memory pack: a page is filled and written", "[bs_memory]") {
  Bench bench;
  bench.pack.write(0, 0xE0);
  bench.pack.write(0, 2); // three bytes
  bench.pack.write(0, 0);
  for (std::uint32_t at = 0; at < 3; ++at) {
    bench.pack.write(0x20 + at, static_cast<std::uint8_t>(0x50 + at));
  }
  bench.write(0x30020, {0x0C, 2, 0});
  CHECK(bench.pack.read(0) == kReady);
  CHECK(bench.pack.peek(0x30020) == 0x50);
  CHECK(bench.pack.peek(0x30022) == 0x52);
  CHECK(bench.pack.peek(0x30023) == 0xFF);
  bench.pack.write(0x30030, 0xFB); // a word, the low byte first
  bench.pack.write(0x30030, 0x34);
  bench.pack.write(0x30030, 0x12);
  CHECK(bench.pack.peek(0x30030) == 0x34);
  CHECK(bench.pack.peek(0x30031) == 0x12);
}

TEST_CASE("Satellaview memory pack: write protection", "[bs_memory]") {
  Bench bench;
  bench.pack.set_writable(false);
  bench.write(0x10000, {0x10, 0x00});
  CHECK(bench.pack.read(0) == (kReady | 0x30));
  CHECK(bench.pack.peek(0x10000) == 0x3C);
  bench.write(0, {0x50, 0x70});
  CHECK(bench.pack.read(0) == kReady);
  bench.write(0, {0x20, 0x12}); // not confirmed
  CHECK(bench.pack.read(0) == (kReady | 0x30));
}
