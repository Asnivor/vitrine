// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/ppu2c02/ppu2c02.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine::devices;

namespace {

// The chip with 16K of its own memory.
struct Machine {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x4000);
  int rises = 0; // of the line between the two halves of the tiles
  bool high = false;
  std::unique_ptr<Ppu2c02<Machine>> ppu;

  explicit Machine(const PpuKind& kind = kPpuNtsc) : ppu(std::make_unique<Ppu2c02<Machine>>(*this, kind)) {
    ppu->power_on();
  }
  std::uint8_t ppu_read(std::uint16_t address) { return memory[address]; }
  void ppu_write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  void ppu_address(std::uint16_t address) {
    const bool now = (address & 0x1000) != 0;
    rises += now && !high ? 1 : 0;
    high = now;
  }

  // Until the picture has been drawn; gives the dots.
  int picture() {
    int dots = 1;
    while (!ppu->tick()) {
      ++dots;
    }
    return dots;
  }
  void go_to(int line, int dot) {
    while (ppu->line() != line || ppu->dot() != dot) {
      ppu->tick();
    }
  }
  void address(std::uint16_t value) {
    ppu->read(2);
    ppu->write(6, static_cast<std::uint8_t>(value >> 8));
    ppu->write(6, static_cast<std::uint8_t>(value));
    for (int dot = 0; dot < 4; ++dot) {
      ppu->tick();
    }
  }
  void put(std::uint16_t place, std::uint8_t value) {
    address(place);
    ppu->write(7, value);
  }
  void scroll(std::uint8_t x, std::uint8_t y) {
    ppu->write(0, 0); // the first page of names: an address has left another
    ppu->read(2);
    ppu->write(5, x);
    ppu->write(5, y);
  }
};

} // namespace

TEST_CASE("2C02: how long a picture takes", "[ppu2c02]") {
  Machine ntsc;
  ntsc.picture();
  CHECK(ntsc.picture() == 262 * 341);
  ntsc.ppu->write(1, 0x08);
  ntsc.picture();
  const int one = ntsc.picture();
  const int other = ntsc.picture();
  CHECK(one + other == 2 * 262 * 341 - 1);
  Machine pal(kPpuPal);
  pal.ppu->write(1, 0x08);
  pal.picture();
  CHECK(pal.picture() == 312 * 341);
}

TEST_CASE("2C02: the blank and its interrupt", "[ppu2c02]") {
  Machine machine;
  machine.ppu->write(0, 0x80);
  machine.picture();
  CHECK_FALSE(machine.ppu->nmi());
  machine.go_to(241, 1);
  CHECK(machine.ppu->nmi());
  CHECK((machine.ppu->peek(2) & 0x80) != 0);
  CHECK((machine.ppu->read(2) & 0x80) != 0);
  CHECK((machine.ppu->read(2) & 0x80) == 0);
  CHECK_FALSE(machine.ppu->nmi());
  machine.go_to(241, 0);
  CHECK((machine.ppu->read(2) & 0x80) == 0); // just before: and then it isn't told at all
  machine.go_to(242, 0);
  CHECK_FALSE(machine.ppu->nmi());
  machine.go_to(241, 1);
  CHECK(machine.ppu->nmi());
  machine.go_to(261, 1);
  CHECK_FALSE(machine.ppu->nmi());
}

TEST_CASE("2C02: its memory by way of the registers", "[ppu2c02]") {
  Machine machine;
  machine.go_to(242, 0);
  machine.put(0x2123, 0x45);
  machine.put(0x2124, 0x67);
  CHECK(machine.memory[0x2123] == 0x45);
  machine.address(0x2123);
  machine.ppu->read(7); // what was read before
  CHECK(machine.ppu->read(7) == 0x45);
  CHECK(machine.ppu->read(7) == 0x67);
  machine.ppu->write(0, 0x04); // down instead of across
  machine.address(0x2000);
  machine.ppu->write(7, 1);
  machine.ppu->write(7, 2);
  CHECK(machine.memory[0x2020] == 2);
  machine.put(0x3F10, 0x21); // the sprites' first colour is the background's
  machine.address(0x3F00);
  CHECK((machine.ppu->read(7) & 0x3F) == 0x21);
}

TEST_CASE("2C02: the background", "[ppu2c02]") {
  Machine machine;
  machine.go_to(242, 0);
  machine.put(0x3F00, 0x0F);
  machine.put(0x3F01, 0x30);
  machine.put(0x3F0D, 0x16);
  for (int row = 0; row < 8; ++row) {
    machine.memory[0x10U + static_cast<unsigned>(row)] = 0x81;
  }
  machine.memory[0x2000] = 1;
  machine.memory[0x2042] = 1; // the third tile of the third row, in the lower right of the first four fours
  machine.memory[0x23C0] = 0xC0;
  SECTION("still") {
    machine.scroll(0, 0);
    machine.ppu->write(1, 0x0A);
    machine.picture();
    machine.picture();
    CHECK(machine.ppu->drawn(0, 0) == 0x30);
    CHECK(machine.ppu->drawn(1, 0) == 0x0F);
    CHECK(machine.ppu->drawn(7, 7) == 0x30);
    CHECK(machine.ppu->drawn(0, 8) == 0x0F);
    CHECK(machine.ppu->drawn(16, 16) == 0x16);
    CHECK(machine.ppu->drawn(23, 23) == 0x16);
  }
  SECTION("moved, without the first column, and with red") {
    machine.scroll(3, 2);
    machine.ppu->write(1, 0x28);
    machine.picture();
    machine.picture();
    CHECK(machine.ppu->drawn(4, 0) == (0x0F | 0x40));
    CHECK(machine.ppu->drawn(13, 14) == (0x16 | 0x40));
    CHECK(machine.ppu->drawn(20, 21) == (0x16 | 0x40));
    CHECK(machine.ppu->drawn(20, 22) == (0x0F | 0x40));
  }
}

TEST_CASE("2C02: sprites", "[ppu2c02]") {
  Machine machine;
  machine.go_to(242, 0);
  machine.put(0x3F00, 0x0F);
  machine.put(0x3F01, 0x30);
  machine.put(0x3F11, 0x21);
  machine.put(0x3F15, 0x22);
  for (unsigned row = 0; row < 8; ++row) {
    machine.memory[0x10U + row] = 0xF0;
    machine.memory[0x20U + row] = 0xFF;
  }
  const auto sprite = [&](unsigned number, std::uint8_t y, std::uint8_t tile, std::uint8_t how, std::uint8_t x) {
    machine.ppu->write(3, static_cast<std::uint8_t>(number * 4));
    for (const std::uint8_t byte : {y, tile, how, x}) {
      machine.ppu->write(4, byte);
    }
  };
  for (unsigned number = 0; number < 64; ++number) {
    sprite(number, 0xFF, 0, 0, 0);
  }
  machine.scroll(0, 0);
  SECTION("in front, behind, turned about, and the first one's hit") {
    machine.memory[0x2000 + 5 * 32 + 5] = 2;
    sprite(0, 39, 1, 0x00, 40);
    sprite(1, 39, 1, 0x61, 100);
    sprite(2, 38, 1, 0x21, 44); // behind the tile, and behind the first where they meet
    machine.ppu->write(1, 0x1E);
    machine.picture();
    CHECK((machine.ppu->peek(2) & 0x40) != 0);
    machine.go_to(39, 0);
    CHECK((machine.ppu->peek(2) & 0x40) == 0);
    machine.picture();
    CHECK(machine.ppu->drawn(40, 40) == 0x21);
    CHECK(machine.ppu->drawn(44, 40) == 0x30);
    CHECK(machine.ppu->drawn(44, 39) == 0x22);
    CHECK(machine.ppu->drawn(100, 40) == 0x0F);
    CHECK(machine.ppu->drawn(104, 40) == 0x22);
    CHECK((machine.ppu->peek(2) & 0x20) == 0);
  }
  SECTION("eight on a line") {
    for (unsigned number = 0; number < 9; ++number) {
      sprite(number, 99, 2, 0, static_cast<std::uint8_t>(16 + number * 16));
    }
    machine.ppu->write(1, 0x1E);
    machine.picture();
    CHECK((machine.ppu->peek(2) & 0x20) != 0);
    CHECK(machine.ppu->drawn(16 + 7 * 16, 100) == 0x21);
    CHECK(machine.ppu->drawn(16 + 8 * 16, 100) == 0x0F);
  }
}

TEST_CASE("2C02: the address line that cartridges count lines by", "[ppu2c02]") {
  Machine machine;
  machine.go_to(242, 0);
  machine.ppu->write(0, 0x08); // the sprites' tiles in the upper half
  machine.ppu->write(1, 0x18);
  machine.picture();
  machine.rises = 0;
  machine.picture();
  CHECK(machine.rises == 241 * 8); // for each of eight sprites, whose names' reads are between
}
