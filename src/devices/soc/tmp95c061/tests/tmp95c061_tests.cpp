// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/soc/tmp95c061/tmp95c061.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Tmp95c061;
using Pin = Tmp95c061::Pin;

// Writes down what serve() asks for.
struct Processor {
  [[nodiscard]] unsigned mask() const { return level; }
  void set_mask(unsigned mask) { level = mask; }
  void wake() { ++woken; }
  void interrupt(std::uint8_t vector) { vectors.push_back(vector); }
  bool transfer(unsigned channel) {
    channels.push_back(channel);
    return --left == 0;
  }
  unsigned level = 0;
  int woken = 0;
  int left = 2;
  std::vector<unsigned> vectors;
  std::vector<unsigned> channels;
};

struct Chip : Tmp95c061 {
  Chip() { power_on(); }
};

} // namespace

TEST_CASE("TMP95C061: the higher priority goes first, then the lower vector", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  chip.write(0x71, 0x24); // INT4 four, INT5 two
  chip.set_pin(Pin::Int5, true);
  chip.set_pin(Pin::Int4, true);
  CHECK(chip.read(0x71) == 0x88);
  CHECK(chip.serve(cpu));
  CHECK(cpu.level == 5);
  CHECK_FALSE(chip.serve(cpu)); // the other waits for the mask
  cpu.level = 0;
  CHECK(chip.serve(cpu));
  CHECK(cpu.vectors == std::vector<unsigned>{0x2C, 0x30});
  CHECK(cpu.woken == 2);
}

TEST_CASE("TMP95C061: a priority of nought or seven never comes, and writing can forget one", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  chip.write(0x71, 0x07);
  chip.set_pin(Pin::Int4, true);
  CHECK_FALSE(chip.serve(cpu));
  chip.write(0x71, 0x0C); // the bit set keeps it
  CHECK(chip.read(0x71) == 0x08);
  chip.write(0x71, 0x04);
  CHECK(chip.read(0x71) == 0);
  CHECK_FALSE(chip.serve(cpu));
}

TEST_CASE("TMP95C061: a transfer in an interrupt's place", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  chip.write(0x7D, 0x30 >> 2); // channel 1 with INT5
  chip.write(0x79, 0x50);
  for (int time = 0; time < 2; ++time) {
    chip.set_pin(Pin::Int5, true);
    chip.set_pin(Pin::Int5, false);
    CHECK(chip.serve(cpu));
  }
  CHECK(cpu.channels == std::vector<unsigned>{1, 1});
  CHECK(cpu.vectors.empty());
  CHECK(chip.serve(cpu)); // and one at its end
  CHECK(cpu.vectors == std::vector<unsigned>{0x78});
  chip.set_pin(Pin::Int5, true);
  CHECK_FALSE(chip.serve(cpu));
}

TEST_CASE("TMP95C061: two timers in a row count the lines", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  chip.write(0x22, 4);
  chip.write(0x23, 3);
  chip.write(0x24, 0x00); // timer 0 from its pin, timer 1 from timer 0
  chip.write(0x73, 0x10);
  chip.write(0x20, 0x03);
  int lines = 0;
  while (!chip.serve(cpu) && lines < 100) {
    chip.set_pin(Pin::Ti0, true);
    chip.set_pin(Pin::Ti0, false);
    ++lines;
  }
  CHECK(lines == 12);
  CHECK(cpu.vectors == std::vector<unsigned>{0x44});
}

TEST_CASE("TMP95C061: the fourth timer's flip-flop at TO3", "[tmp95c061]") {
  Chip chip;
  chip.write(0x27, 10);
  chip.write(0x28, 0x04); // timer 3 every 128 clocks
  chip.write(0x25, 0xBF); // cleared, then turned by timer 3
  chip.write(0x20, 0x88);
  int clocks = 0;
  while (!chip.take_to3() && clocks < 10000) {
    chip.step(2);
    clocks += 2;
  }
  CHECK(clocks == 1280);
  clocks = 0;
  while (!chip.take_to3() && clocks < 10000) {
    chip.step(2);
    clocks += 2;
  }
  CHECK(clocks == 2560);
}

TEST_CASE("TMP95C061: a timer of sixteen bits", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  chip.write(0x32, 0x2C); // 300
  chip.write(0x33, 0x01);
  chip.write(0x38, 0x25); // every 128 clocks, back to nought at the second
  chip.write(0x75, 0x30);
  chip.write(0x20, 0x90);
  int clocks = 0;
  while (!chip.serve(cpu) && clocks < 100000) {
    chip.step(4);
    clocks += 4;
  }
  CHECK(clocks == 300 * 128);
  CHECK(cpu.vectors == std::vector<unsigned>{0x54});
}

TEST_CASE("TMP95C061: the converter", "[tmp95c061]") {
  Chip chip;
  chip.set_analog(0, 0x3FF);
  chip.write(0x6D, 0x04);
  CHECK((chip.read(0x6D) & 0xC0) == 0x40);
  chip.step(160);
  CHECK((chip.read(0x6D) & 0xC0) == 0x80);
  CHECK((chip.read(0x70) & 0x80) != 0);
  CHECK(chip.read(0x61) == 0xFF);
  CHECK(chip.read(0x60) == 0xFF);
  CHECK((chip.read(0x70) & 0x80) == 0);
}

TEST_CASE("TMP95C061: the selects", "[tmp95c061]") {
  Chip chip;
  CHECK(chip.select(0x200000) == Tmp95c061::kNoSelect);
  chip.write(0x3C, 0x20); // 2M from 200000h
  chip.write(0x3D, 0xFF);
  chip.write(0x68, 0x17);
  chip.write(0x3E, 0x80); // and 800000h
  chip.write(0x3F, 0x7F);
  chip.write(0x69, 0x13);
  CHECK(chip.select(0x200000) == 0);
  CHECK(chip.select(0x3FFFFF) == 0);
  CHECK(chip.select(0x400000) == Tmp95c061::kNoSelect);
  CHECK(chip.select(0x9FFFFF) == 1);
  CHECK_FALSE(chip.access(0).wide);
  CHECK(chip.access(1).wide);
  CHECK(chip.access(1).clocks == 2);
}

TEST_CASE("TMP95C061: the interrupt that nothing holds back", "[tmp95c061]") {
  Chip chip;
  Processor cpu;
  cpu.level = 7;
  chip.set_pin(Pin::Nmi, false);
  CHECK_FALSE(chip.serve(cpu));
  chip.set_pin(Pin::Nmi, true);
  chip.set_nmi_enabled(true);
  chip.set_pin(Pin::Nmi, false);
  CHECK(chip.serve(cpu));
  CHECK(cpu.level == 7);
  CHECK(cpu.vectors == std::vector<unsigned>{0x20});
}
