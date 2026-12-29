// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/maria/maria.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

using vitrine::devices::Maria;

namespace {

// The chip with 64K of memory, in which there is one zone after another from 2000h on.
struct Machine {
  Maria maria;
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  std::array<std::uint8_t, Maria::kVisibleWidth> row{};

  Machine() {
    maria.reset();
    maria.write(0x0C, 0x20);
    maria.write(0x10, 0x00);
    for (std::uint8_t reg = 0; reg < 0x20; ++reg) {
      if ((reg & 3) != 0) {
        maria.write(reg, reg);
      }
    }
    maria.write(0x1C, 0x40);         // the DMA on, 160 dots of two bits
    put(0x2000, {0x00, 0x30, 0x00}); // a zone of one line
    put(0x2003, {0x0F, 0x40, 0x00}); // and an empty one
  }
  void put(std::size_t address, std::initializer_list<std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
      memory[address++] = byte;
    }
  }
  int dma() {
    return maria.dma(Maria::kDmaClock, [this](std::uint16_t address) { return memory[address]; });
  }
  void go_to(int line) {
    while (maria.line() != line) {
      maria.next_line(263);
    }
  }
  // The first zone's line, as it is shown; gives the clocks of its DMA.
  int show() {
    go_to(Maria::kBlankLines);
    dma();
    maria.next_line(263);
    const int clocks = dma();
    maria.next_line(263);
    maria.draw(Maria::kLineClocks, row, {});
    return clocks;
  }
  [[nodiscard]] int dot(int number) const { return row[static_cast<std::size_t>(Maria::kBorder + number)]; }
};

} // namespace

TEST_CASE("MARIA: an object in each mode", "[maria]") {
  Machine machine;
  machine.put(0x5000, {0x1B, 0xE4});
  SECTION("two bits a cell") {
    machine.put(0x3000, {0x00, 0x20 | 0x1E, 0x50, 10, 0, 0}); // the second palette, two bytes
    machine.show();
    CHECK(machine.dot(19) == 0);
    CHECK(machine.dot(20) == 0); // 0 is clear
    CHECK(machine.dot(22) == 5);
    CHECK(machine.dot(23) == 5);
    CHECK(machine.dot(24) == 6);
    CHECK(machine.dot(26) == 7);
    CHECK(machine.dot(28) == 7);
    CHECK(machine.dot(32) == 5);
    CHECK(machine.dot(34) == 0);
  }
  SECTION("four bits") {
    machine.put(0x3000, {0x00, 0xC0, 0x50, 0x80 | 0x1F, 10, 0, 0}); // one byte, from the upper four palettes
    machine.show();
    CHECK(machine.dot(20) == 0); // 18h, whose lower two bits make it clear
    CHECK(machine.dot(22) == 0x1D);
  }
  SECTION("320 dots of one bit") {
    machine.maria.write(0x1C, 0x43);
    machine.put(0x3000, {0x00, 0x1F, 0x50, 0, 0, 0});
    machine.show();
    const std::array<int, 8> expected = {0, 0, 0, 2, 2, 0, 2, 2}; // 1Bh
    for (int dot = 0; dot < 8; ++dot) {
      CHECK(machine.dot(dot) == expected[static_cast<std::size_t>(dot)]);
    }
  }
}

TEST_CASE("MARIA: the clocks that it takes", "[maria]") {
  Machine machine;
  SECTION("an empty line") { CHECK(machine.show() == 2 + 8 + 12); }
  SECTION("an object of four bytes, with a short header and with a long one") {
    machine.put(0x3000, {0x00, 0x1C, 0x50, 0, 0x00, 0x40, 0x50, 0x1C, 20, 0, 0});
    CHECK(machine.show() == 2 + 8 + 12 + 10 + 12 + 8 + 12);
  }
  SECTION("four letters, of a byte and of two") {
    machine.put(0x3000, {0x00, 0x60, 0x50, 0x1C, 0, 0, 0});
    CHECK(machine.show() == 2 + 10 + 4 * 6 + 8 + 12);
    machine.maria.write(0x1C, 0x50);
    CHECK(machine.show() == 2 + 10 + 4 * 9 + 8 + 12);
  }
}

TEST_CASE("MARIA: holes, and a zone that asks for an interrupt", "[maria]") {
  Machine machine;
  machine.memory[0x8800] = 0x55;
  machine.memory[0x9000] = 0x55;
  machine.put(0x3000, {0x00, 0x1F, 0x88, 0, 0x00, 0x1F, 0x90, 8, 0, 0});
  SECTION("none") {
    machine.show();
    CHECK(machine.dot(0) == 1);
    CHECK(machine.dot(16) == 1);
  }
  SECTION("the odd 2K") {
    machine.memory[0x2000] = 0x20;
    machine.show();
    CHECK(machine.dot(0) == 0);
    CHECK(machine.dot(16) == 1);
  }
  SECTION("the odd 4K") {
    machine.memory[0x2000] = 0x40;
    machine.show();
    CHECK(machine.dot(0) == 1);
    CHECK(machine.dot(16) == 0);
  }
  CHECK_FALSE(machine.maria.take_interrupt());
  machine.memory[0x2003] |= 0x80;
  machine.show();
  CHECK(machine.maria.take_interrupt());
  CHECK_FALSE(machine.maria.take_interrupt());
}

TEST_CASE("MARIA: the lines of a frame", "[maria]") {
  Machine machine;
  int lines = 0;
  do {
    ++lines;
    CHECK((machine.maria.read(0x08) == 0x80) == (machine.maria.line() < Maria::kBlankLines));
  } while (!machine.maria.next_line(263));
  CHECK(lines == 263);
  CHECK_FALSE(machine.maria.wants_bus());
  machine.go_to(Maria::kBlankLines);
  CHECK(machine.maria.wants_bus());
  machine.maria.write(0x1C, 0x60);
  CHECK_FALSE(machine.maria.wants_bus());
}
