// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SPC7110's registers; Far East of Eden Zero tries the unpacking ([snes]).

#include "devices/logic/spc7110/spc7110.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::Spc7110;

namespace {

struct Bench {
  std::vector<std::uint8_t> program = std::vector<std::uint8_t>(0x100000);
  std::vector<std::uint8_t> data = std::vector<std::uint8_t>(0x400000);
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x2000);
  Spc7110 chip{program, data, ram};

  void set(unsigned number, std::initializer_list<unsigned> bytes) {
    for (const unsigned byte : bytes) {
      chip.write_register(number++, static_cast<std::uint8_t>(byte));
    }
  }
  std::uint32_t get(unsigned number, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned byte = 0; byte < bytes; ++byte) {
      value |= static_cast<std::uint32_t>(chip.read_register(number + byte)) << (byte * 8);
    }
    return value;
  }
};

} // namespace

TEST_CASE("SPC7110: products and quotients take their time", "[spc7110]") {
  Bench bench;
  bench.set(0x20, {0x34, 0x12, 0x00, 0x00, 0x00, 0x01});
  CHECK(bench.get(0x2F, 1) == 0x81);
  bench.chip.run(40);
  CHECK(bench.get(0x2F, 1) == 0x01);
  CHECK(bench.get(0x28, 4) == 0x123400);
  bench.set(0x2E, {1});
  bench.set(0x20, {0x18, 0xFC, 0xFF, 0xFF}); // -1000
  bench.set(0x26, {0x07, 0x00});
  bench.chip.run(50);
  CHECK(bench.get(0x28, 4) == 0xFFFFFF72); // -142
  CHECK(bench.get(0x2C, 2) == 0xFFFA);     // -6
}

TEST_CASE("SPC7110: the data's port steps", "[spc7110]") {
  Bench bench;
  for (std::size_t index = 0; index < 64; ++index) {
    bench.data[0x200 + index] = static_cast<std::uint8_t>(index);
  }
  bench.set(0x34, {2});
  bench.set(0x11, {0x00, 0x02, 0x00});
  bench.set(0x18, {0});
  CHECK(bench.get(0x10, 1) == 0);
  CHECK(bench.get(0x10, 1) == 1);
  bench.set(0x16, {0x10, 0x00});
  bench.set(0x18, {1});
  CHECK(bench.get(0x10, 1) == 2);
  CHECK(bench.get(0x10, 1) == 18);
  CHECK(bench.get(0x11, 3) == 0x222);
}

TEST_CASE("SPC7110: the memories", "[spc7110]") {
  Bench bench;
  bench.program[0x8010] = 1;
  bench.data[0x000010] = 2;
  bench.data[0x300010] = 3;
  bench.set(0x34, {2});
  CHECK(bench.chip.read_rom(0x008010) == 1);
  CHECK(bench.chip.read_rom(0x100010) == 2);
  bench.set(0x31, {3});
  CHECK(bench.chip.read_rom(0x100010) == 3);
  bench.chip.write_ram(5, 9);
  CHECK(bench.chip.read_ram(5) == 0);
  bench.set(0x30, {0x80});
  bench.chip.write_ram(5, 9);
  CHECK(bench.chip.read_ram(5) == 9);
}

TEST_CASE("SPC7110: unpacking has to be ready first", "[spc7110]") {
  Bench bench;
  bench.set(0x34, {2});
  bench.set(0x01, {0x00, 0x01, 0x00, 0x00}); // the first entry of a table at 100h: one plane, from 0
  bench.set(0x05, {0x00, 0x00});
  CHECK(bench.get(0x0C, 1) == 0);
  bench.chip.run(30);
  CHECK(bench.get(0x0C, 1) == 0x80);
  bench.set(0x09, {0x08, 0x00});
  for (int line = 0; line < 8; ++line) {
    CHECK(bench.get(0x00, 1) == 0);
  }
  CHECK(bench.get(0x09, 2) == 0);
}
