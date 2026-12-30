// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/b6000/b6000.h"
#include "devices/cpu/b6000/b6000_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Pins {
  std::uint8_t kb = 0;
  std::uint8_t din = 0;
  std::uint16_t strobes = 0;
  std::uint16_t segments = 0;
  bool speaker = false;

  void instruction_start(std::uint16_t /*address*/) {}
  [[nodiscard]] std::uint8_t read_kb() const { return kb; }
  [[nodiscard]] std::uint8_t read_din() const { return din; }
  void write_strobes(std::uint16_t lines) { strobes = lines; }
  void write_segments(std::uint16_t lines) { segments = lines; }
  void write_speaker(bool level) { speaker = level; }
};

std::size_t after(std::size_t counter) {
  const std::size_t feedback = ((counter & 0x3E) == 0 ? 1u : 0u) ^ (((counter >> 1) ^ counter) & 1u);
  return (counter >> 1) | (feedback << 5);
}

class Chip {
public:
  explicit Chip(B6000Model model) : model_(model), rom_(B6000<Pins>::program_size(model)) {}

  // Code from a place in a page on.
  void write(std::size_t page, std::size_t place, std::initializer_list<std::uint8_t> code) {
    for (const std::uint8_t opcode : code) {
      rom_[page * 64 + place] = opcode;
      place = after(place);
    }
  }
  void start() {
    cpu = std::make_unique<B6000<Pins>>(pins, model_, rom_);
    cpu->power_on();
  }
  void run(int instructions) {
    for (int count = 0; count < instructions; ++count) {
      cpu->step();
    }
  }

  Pins pins;
  std::unique_ptr<B6000<Pins>> cpu;

private:
  B6000Model model_;
  std::vector<std::uint8_t> rom_;
};

// Constants are written upside down.
constexpr std::uint8_t lax(int value) { return static_cast<std::uint8_t>(0x40 | (~value & 0x0F)); }
constexpr std::uint8_t adx(int value) { return static_cast<std::uint8_t>(0x60 | (~value & 0x0F)); }

} // namespace

TEST_CASE("B6000: the program counter passes through a whole page", "[b6000]") {
  Chip chip(B6000Model::B6000);
  chip.start();
  CHECK(chip.cpu->next_address() == 0x1C0);
  std::set<std::uint16_t> seen;
  for (int count = 0; count < 64; ++count) {
    seen.insert(chip.cpu->next_address());
    chip.run(1);
  }
  CHECK(seen.size() == 64);
  CHECK(chip.cpu->next_address() == 0x1C0);
}

TEST_CASE("B6000: memory, addresses and the adder", "[b6000]") {
  Chip chip(B6000Model::B6100);
  // LB 1,7; NOP while the new file arrives; LAX 9, EXC 0,-1 (9 at 17), LAX 5, NOP, EXC 0,+1 (5 at 16), NOP, LDA, ADX 8
  chip.write(0, 0, {0x21, 0x00, lax(9), 0x5C, lax(5), 0x00, 0x54, 0x00, 0x50, adx(8), lax(1), lax(2)});
  chip.start();
  chip.run(4);
  CHECK(chip.cpu->ram()[0x17] == 9);
  chip.run(3);
  CHECK(chip.cpu->ram()[0x16] == 5);
  chip.run(2);
  CHECK(chip.cpu->accumulator() == 9);
  chip.run(1);
  CHECK(chip.cpu->accumulator() == 1); // 17: a carry, so nothing is skipped
  chip.run(1);
  CHECK(chip.cpu->accumulator() == 1);
}

TEST_CASE("B6000: an addition without a carry skips the next instruction, which takes its time", "[b6000]") {
  Chip chip(B6000Model::B6100);
  chip.write(0, 0, {lax(3), adx(4), lax(0), 0x78});
  chip.start();
  chip.run(3);
  CHECK(chip.cpu->accumulator() == 7);
  chip.run(1);
  CHECK(chip.cpu->accumulator() == 8);
}

TEST_CASE("B6000: a subroutine is called and comes back to the skipped instruction", "[b6000]") {
  Chip chip(B6000Model::B6100);
  chip.write(0, 0, {0x80 | 0x15, lax(4), lax(6)}); // TRA 0,15
  chip.write(13, 0x15, {lax(2), 0x18, 0x00});      // the file's last page is page 15
  chip.start();
  chip.run(2);
  CHECK(chip.cpu->next_address() == (15 * 64 + 0x15));
  chip.run(1);
  CHECK(chip.cpu->accumulator() == 2);
  chip.run(2);
  CHECK(chip.cpu->next_address() == after(0));
  chip.run(2);
  CHECK(chip.cpu->accumulator() == 6);
}

TEST_CASE("B6000: a long jump is made of a TRA and a TL", "[b6000]") {
  Chip chip(B6000Model::B6100);
  chip.write(0, 0, {0xC0 | 0x07, 0x35}); // TRA 1,7; TL 5
  chip.start();
  chip.run(2);
  CHECK(chip.cpu->next_address() == 5 * 64 + 7);
}

TEST_CASE("B6000: segments add up until a new strobe, and the carry is heard", "[b6000]") {
  Chip chip(B6000Model::B6100);
  // LB 0,7, LAX 1, EXC 0,0, TKBS (a 1), LAX 13, EXC 0,0, TKBS (segment 8), LAX 3, ATBZ, SC
  chip.write(0, 0, {0x20, lax(1), 0x58, 0x03, lax(13), 0x58, 0x03, lax(3), 0x76, 0x0C});
  chip.start();
  chip.run(4);
  CHECK(chip.pins.segments == 0x06);
  chip.run(3);
  CHECK(chip.pins.segments == 0x86);
  chip.run(2);
  CHECK(chip.pins.segments == 0);
  CHECK(chip.pins.strobes == 0x08);
  CHECK(!chip.pins.speaker);
  chip.run(1);
  CHECK(chip.pins.speaker);

  Chip first(B6000Model::B6000);
  first.write(7, 0, {0x3B, 0x03}); // SC, TKBS
  first.start();
  first.run(1);
  CHECK(!first.pins.speaker);
  first.run(1);
  CHECK(first.pins.speaker);
}

TEST_CASE("B6000: the inputs", "[b6000]") {
  Chip chip(B6000Model::B6100);
  chip.write(0, 0, {lax(8), 0x6F, 0x00, 0x05, lax(1), lax(2)}); // READ, NOP, TDIN 1
  chip.pins.kb = 5;
  chip.pins.din = 1;
  chip.start();
  chip.run(2);
  CHECK(chip.cpu->accumulator() == 13);
  chip.run(4);
  CHECK(chip.cpu->accumulator() == 2);
  chip.pins.kb = 0;
  Chip first(B6000Model::B6000);
  first.write(7, 0, {lax(0), 0x6F});
  first.pins.kb = 5;
  first.start();
  first.run(2);
  CHECK(first.cpu->accumulator() == 10); // the B6000 adds the complement
}

TEST_CASE("B6000: names of the instructions", "[b6000]") {
  CHECK(disassemble_b6000(B6000Model::B6100, 0x0C) == "SC");
  CHECK(disassemble_b6000(B6000Model::B6000, 0x3B) == "SC");
  CHECK(disassemble_b6000(B6000Model::B6100, 0x3B) == "TL 11");
  CHECK(disassemble_b6000(B6000Model::B6100, lax(4)) == "LAX 4");
  CHECK(disassemble_b6000(B6000Model::B6100, 0x95) == "TRA 0,$15");
  CHECK(disassemble_b6000(B6000Model::B6100, 0x54) == "EXC 0,+1");
}

TEST_CASE("B6000: a program of the wrong size is refused", "[b6000]") {
  Pins pins;
  const std::vector<std::uint8_t> rom(0x200);
  CHECK_THROWS_AS(B6000<Pins>(pins, B6000Model::B6100, rom), std::runtime_error);
}
