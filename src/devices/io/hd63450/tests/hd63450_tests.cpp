// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/hd63450/hd63450.h"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <vector>

using vitrine::devices::Hd63450;

namespace {

struct Memory {
  bool dma_read8(std::uint32_t address, int, std::uint8_t& value) {
    if (address >= bytes.size()) {
      return false;
    }
    value = bytes[address];
    return true;
  }
  bool dma_write8(std::uint32_t address, int, std::uint8_t value) {
    if (address >= bytes.size()) {
      return false;
    }
    bytes[address] = value;
    return true;
  }
  bool dma_read16(std::uint32_t address, int, std::uint16_t& value) {
    ++words;
    if (address + 1 >= bytes.size()) {
      return false;
    }
    value = static_cast<std::uint16_t>(bytes[address] << 8 | bytes[address + 1]);
    return true;
  }
  bool dma_write16(std::uint32_t address, int, std::uint16_t value) {
    ++words;
    if (address + 1 >= bytes.size()) {
      return false;
    }
    bytes[address] = static_cast<std::uint8_t>(value >> 8);
    bytes[address + 1] = static_cast<std::uint8_t>(value);
    return true;
  }
  void dma_done(int channel) { done |= 1 << channel; }

  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x1000);
  int words = 0;
  int done = 0;
};

struct Bench {
  Bench() {
    chip.reset();
    for (std::size_t i = 0; i < 16; ++i) {
      memory.bytes[0x100 + i] = static_cast<std::uint8_t>(0xA0 + i);
    }
  }
  void word(int reg, int value) {
    chip.write(reg, static_cast<std::uint8_t>(value >> 8));
    chip.write(reg + 1, static_cast<std::uint8_t>(value));
  }
  void address(int reg, int value) {
    word(reg, value >> 16);
    word(reg + 2, value & 0xFFFF);
  }
  void setup(int channel, int dcr, int ocr, int scr, int count, int memory_address, int device_address) {
    const int base = channel * 0x40;
    chip.write(base + 4, static_cast<std::uint8_t>(dcr));
    chip.write(base + 5, static_cast<std::uint8_t>(ocr));
    chip.write(base + 6, static_cast<std::uint8_t>(scr));
    word(base + 0x0A, count);
    address(base + 0x0C, memory_address);
    address(base + 0x14, device_address);
  }
  int run(int limit = 1000) {
    int transfers = 0;
    while (transfers < limit && chip.wants_bus(0)) {
      chip.transfer(0, memory);
      ++transfers;
    }
    return transfers;
  }

  Hd63450 chip;
  Memory memory;
};

} // namespace

TEST_CASE("HD63450 copies words at the maximum rate and interrupts", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(2, 0x08, 0x11, 0x05, 4, 0x100, 0x200);
  bench.chip.write(0x80 + 0x25, 0x68);
  bench.chip.write(0x80 + 0x07, 0x88);
  CHECK(bench.chip.read(0x80) == 0x08);
  CHECK(bench.run() == 4);
  CHECK(bench.chip.read(0x80) == 0x80);
  CHECK(bench.memory.bytes[0x207] == 0xA7);
  CHECK(bench.memory.done == 4);
  CHECK(bench.chip.acknowledge() == 0x68);
  bench.chip.write(0x80, 0xFF);
  CHECK_FALSE(bench.chip.irq());
}

TEST_CASE("HD63450 steps an 8-bit port by two addresses", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(2, 0x00, 0x01, 0x05, 4, 0x100, 0x201);
  bench.chip.write(0x87, 0x80);
  CHECK(bench.run() == 4);
  CHECK(bench.memory.bytes[0x201] == 0xA0);
  CHECK(bench.memory.bytes[0x202] == 0x00);
  CHECK(bench.memory.bytes[0x207] == 0xA3);
}

TEST_CASE("HD63450 packs bytes between 16-bit ports", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(2, 0x08, 0x01, 0x05, 5, 0x100, 0x200);
  bench.chip.write(0x87, 0x80);
  CHECK(bench.run() == 3);
  CHECK(bench.memory.words == 4);
  CHECK(bench.memory.bytes[0x204] == 0xA4);
  CHECK(bench.memory.bytes[0x205] == 0x00);
}

TEST_CASE("HD63450 waits for an external request", "[x68000][hd63450]") {
  Bench bench;
  bench.memory.bytes[0x301] = 0x5A;
  bench.setup(0, 0x80, 0xB2, 0x04, 2, 0x400, 0x301);
  bench.chip.write(0x07, 0x80);
  CHECK_FALSE(bench.chip.wants_bus(0));
  bench.chip.set_request(0, true);
  REQUIRE(bench.chip.wants_bus(0));
  bench.chip.transfer(0, bench.memory);
  CHECK(bench.memory.bytes[0x400] == 0x5A);
  bench.chip.set_request(0, false);
  CHECK_FALSE(bench.chip.wants_bus(0));
  CHECK(bench.chip.read(0x0B) == 1);
}

TEST_CASE("HD63450 follows array and linked chains", "[x68000][hd63450]") {
  const bool linked = GENERATE(false, true);
  Bench bench;
  const auto put = [&](std::size_t at, int value) {
    bench.memory.bytes[at] = static_cast<std::uint8_t>(value >> 8);
    bench.memory.bytes[at + 1] = static_cast<std::uint8_t>(value);
  };
  if (linked) {
    put(0x502, 0x100);
    put(0x504, 1);
    put(0x508, 0x540);
    put(0x542, 0x108);
    put(0x544, 2);
  } else {
    put(0x502, 0x100);
    put(0x504, 1);
    put(0x508, 0x108);
    put(0x50A, 2);
  }
  bench.setup(2, 0x08, linked ? 0x1D : 0x19, 0x05, 0, 0, 0x200);
  bench.word(0x9A, 2);
  bench.address(0x9C, 0x500);
  bench.chip.write(0x87, 0x80);
  CHECK(bench.run() == 3);
  CHECK(bench.chip.read(0x80) == 0x80);
  CHECK(bench.memory.bytes[0x201] == 0xA1);
  CHECK(bench.memory.bytes[0x202] == 0xA8);
  CHECK(bench.memory.bytes[0x205] == 0xAB);
}

TEST_CASE("HD63450 continues with the base registers", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(3, 0x08, 0x11, 0x05, 1, 0x100, 0x200);
  bench.word(0xDA, 1);
  bench.address(0xDC, 0x10E);
  bench.chip.write(0xC7, 0xC8);
  REQUIRE(bench.chip.wants_bus(0));
  bench.chip.transfer(0, bench.memory);
  CHECK(bench.chip.read(0xC0) == 0x48);
  CHECK(bench.chip.irq());
  bench.chip.write(0xC0, 0x40);
  CHECK_FALSE(bench.chip.irq());
  CHECK(bench.run() == 1);
  CHECK(bench.memory.bytes[0x202] == 0xAE);
  CHECK(bench.chip.read(0xC0) == 0x80);
}

TEST_CASE("HD63450 reports its errors", "[x68000][hd63450]") {
  Bench bench;
  // A bus error at the device address.
  bench.setup(2, 0x08, 0x11, 0x05, 2, 0x100, 0x2000);
  bench.chip.write(0xA7, 0x69);
  bench.chip.write(0x87, 0x88);
  bench.run();
  CHECK(bench.chip.read(0x80) == 0x90);
  CHECK(bench.chip.read(0x81) == 0x0A);
  CHECK(bench.chip.acknowledge() == 0x69);
  // Starting without clearing the status.
  bench.chip.write(0x87, 0x80);
  CHECK(bench.chip.read(0x81) == 0x02);
  bench.chip.write(0x80, 0xFF);
  CHECK(bench.chip.read(0x81) == 0x00);
  // A count of nothing.
  bench.setup(2, 0x08, 0x11, 0x05, 0, 0x100, 0x200);
  bench.chip.write(0x87, 0x80);
  CHECK(bench.chip.read(0x81) == 0x0D);
}

TEST_CASE("HD63450 keeps to the limited rate's bursts", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(2, 0x08, 0x10, 0x05, 100, 0x100, 0x200);
  bench.chip.write(0xFF, 0x01); // 16 clocks in 64
  bench.chip.write(0x87, 0x80);
  CHECK(bench.chip.wants_bus(0));
  CHECK(bench.chip.wants_bus(15));
  CHECK_FALSE(bench.chip.wants_bus(16));
  CHECK_FALSE(bench.chip.wants_bus(63));
  CHECK(bench.chip.wants_bus(64));
}

TEST_CASE("HD63450 state round trip", "[x68000][hd63450]") {
  Bench bench;
  bench.setup(2, 0x08, 0x11, 0x05, 4, 0x100, 0x200);
  bench.chip.write(0x87, 0x80);
  bench.chip.transfer(0, bench.memory);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  bench.chip.sync_state(writer);
  Bench other;
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  other.chip.sync_state(reader);
  CHECK(other.run() == 3);
  CHECK(other.memory.bytes[0x207] == 0xA7);
}
