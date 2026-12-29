// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/h8_328/h8_328.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace {

struct Board {
  using Chip = vitrine::devices::H8328<Board>;

  explicit Board(std::initializer_list<std::uint8_t> program = {}) {
    rom[0] = 0x01; // the start at 0100h
    std::ranges::copy(program, rom.begin() + 0x100);
    chip.power_on();
  }
  std::uint8_t h8_328_read(std::uint16_t address) const { return outside[address]; }
  void h8_328_write(std::uint16_t address, std::uint8_t value) { outside[address] = value; }
  static std::uint8_t h8_328_pins(unsigned port) { return static_cast<std::uint8_t>(0xF0 | port); }
  static std::uint8_t h8_328_analog(unsigned channel) { return static_cast<std::uint8_t>(0x40 + channel); }
  void h8_328_output(unsigned timer, bool level, int ago) {
    if (timer == 0 && level != high) {
      high = level;
      edges.push_back(now - ago);
    }
  }
  void h8_328_elapsed(int states) { now += states; }
  void h8_328_instruction(std::uint16_t /*pc*/, bool interrupted) { entered += interrupted ? 1 : 0; }

  void put(unsigned index, unsigned value) {
    chip.h8_write(static_cast<std::uint16_t>(0xFF00 | index), static_cast<std::uint8_t>(value));
  }
  std::uint8_t get(unsigned index) { return chip.h8_read(static_cast<std::uint16_t>(0xFF00 | index)); }
  void run(int states) {
    const int end = now + states;
    while (now < end) {
      chip.step();
    }
  }

  std::array<std::uint8_t, Chip::kRomSize> rom{};
  std::array<std::uint8_t, 0x10000> outside{};
  Chip chip{*this, rom};
  int now = 0;
  bool high = false;
  int entered = 0;
  std::vector<int> edges;
};

} // namespace

TEST_CASE("H8/328: where memory is, and how fast", "[h8_328]") {
  Board board;
  board.outside[0x0100] = 0x77;
  CHECK(board.chip.h8_read(0x0000) == 0x01);
  CHECK(board.chip.h8_states(0x0100, true) == 2);
  CHECK(board.chip.h8_states(0x8000, true) == 6);
  CHECK(board.chip.h8_states(0x8000, false) == 3);
  board.chip.h8_write(0xFB80, 0x12);
  board.chip.h8_write(0xFB7F, 0x34);
  CHECK(board.chip.ram()[0] == 0x12);
  CHECK(board.outside[0xFB7F] == 0x34);
  board.chip.h8_write(0xFF86, 0x56); // between the RAM and the registers
  CHECK(board.outside[0xFF86] == 0x56);
  board.chip.set_rom_outside(true);
  CHECK(board.chip.h8_read(0x0100) == 0x77);
  CHECK(board.chip.h8_states(0x0100, true) == 6);
}

TEST_CASE("H8/328: ports", "[h8_328]") {
  Board board;
  CHECK(board.get(0xB7) == 0xF4);
  board.put(0xB5, 0x0F);
  board.put(0xB7, 0x3A);
  CHECK(board.get(0xB7) == 0xFA);
  CHECK(board.chip.driven(4) == 0xFA);
  CHECK(board.get(0xBE) == 0xF7);
}

TEST_CASE("H8/328: the free-running timer interrupts every ten milliseconds", "[h8_328]") {
  Board board{0x07, 0x00, 0x40, 0xFE}; // ldc #0, ccr; bra to itself
  board.rom[32] = 0x02;                // vector 16: 0200h
  // mov.b @FF91h, r0l; mov.b #1, r0l; mov.b r0l, @FF91h; rte
  const std::array<std::uint8_t, 8> handler = {0x28, 0x91, 0xF8, 0x01, 0x38, 0x91, 0x56, 0x70};
  std::ranges::copy(handler, board.rom.begin() + 0x200);
  board.put(0x96, 0x02);
  board.put(0x94, 0x09);
  board.put(0x95, 0xC4);
  board.put(0x91, 0x01);
  board.put(0x90, 0x08);
  board.run(8'000'000);
  CHECK(board.entered == 99); // 2501 counts of 32 states each
}

TEST_CASE("H8/328: the first byte timer makes a tone", "[h8_328]") {
  Board board{0x40, 0xFE};
  board.put(0xC3, 0xFB);
  board.put(0xC8, 0x13);
  board.put(0xCA, 0x07);
  board.put(0xCB, 0x0F);
  board.put(0xC9, 0x06);
  board.run(20'000);
  REQUIRE(board.edges.size() >= 4);
  CHECK(board.edges[1] - board.edges[0] == 8 * 256);
  CHECK(board.edges[2] - board.edges[1] == 8 * 256);
  CHECK(board.get(0xC9) == 0xD6); // both comparisons have been equal
  board.put(0xC9, 0x05);          // which clears them, and keeps the output low
  CHECK(board.get(0xC9) == 0x15);
  board.run(8'000);
  CHECK_FALSE(board.high);
}

TEST_CASE("H8/328: the converter", "[h8_328]") {
  Board board{0x40, 0xFE};
  board.put(0xE8, 0x22);
  board.run(230);
  CHECK((board.get(0xE8) & 0x80) == 0);
  board.run(20);
  CHECK(board.get(0xE8) == 0x82);
  CHECK(board.get(0xE4) == 0x42);
  board.put(0xE8, 0x02);
  CHECK(board.get(0xE8) == 0x02);
  board.put(0xE8, 0x3D); // the fifth and sixth channel in turn, faster
  board.run(250);
  CHECK(board.get(0xE0) == 0x44);
  CHECK(board.get(0xE2) == 0x45);
  CHECK((board.get(0xE8) & 0xA0) == 0xA0);
}

TEST_CASE("H8/328: the serial port sends in its time", "[h8_328]") {
  Board board{0x40, 0xFE};
  board.put(0xD9, 0x67);
  board.put(0xDA, 0x20);
  board.put(0xDB, 0x55);
  CHECK(board.get(0xDC) == 0x87);
  board.put(0xDC, 0x07);
  board.run(8);
  CHECK(board.get(0xDC) == 0x83); // room for the next, but not sent
  board.run(10 * 3328 - 20);
  CHECK(board.get(0xDC) == 0x83);
  board.run(40);
  CHECK(board.get(0xDC) == 0x87);
}

TEST_CASE("H8/328: a state in the middle", "[h8_328]") {
  Board board{0x40, 0xFE};
  board.put(0xC8, 0x0B);
  board.put(0xCA, 0x20);
  board.put(0xE8, 0x21);
  board.run(100);
  std::vector<std::byte> saved;
  auto out = vitrine::emu::StateArchive::writer(saved);
  board.chip.sync_state(out);
  board.run(30'000);
  const auto count = board.get(0xCC);
  auto in = vitrine::emu::StateArchive::reader(saved);
  board.chip.sync_state(in);
  CHECK((board.get(0xE8) & 0x80) == 0);
  board.run(30'000);
  CHECK(board.get(0xCC) == count);
}
