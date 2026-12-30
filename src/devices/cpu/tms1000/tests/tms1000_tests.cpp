// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TMS1000 family's instructions, addressing and outputs against Texas Instruments' programmer's reference manual.

#include "devices/cpu/tms1000/tms1000.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine::devices;

struct Pins {
  std::uint8_t k = 0;
  std::uint32_t r = 0;
  std::uint16_t o = 0;
  int fetches = 0;
  int powered_off = 0;

  void instruction_start(std::uint16_t /*address*/) { ++fetches; }
  [[nodiscard]] std::uint8_t read_k() const { return k; }
  void write_r(std::uint32_t lines) { r = lines; }
  void write_o(std::uint16_t lines) { o = lines; }
  void power_off() { ++powered_off; }
};

// The output array that puts its five inputs on the first five outputs.
constexpr std::string_view kPlainOutputs = ".i 5\n.o 8\n1---- 10000000\n-1--- 01000000\n--1-- 00100000\n"
                                           "---1- 00010000\n----1 00001000\n.e\n";

std::vector<std::uint8_t> bytes_of(std::string_view text) { return {text.begin(), text.end()}; }

// The program counter's order within a page.
std::uint16_t after(std::uint16_t counter) {
  const bool alike = ((counter >> 5) & 1) == ((counter >> 4) & 1);
  const bool in = counter == 0x1F || (alike && counter != 0x3F);
  return static_cast<std::uint16_t>(((counter << 1) | (in ? 1 : 0)) & 0x3F);
}

// A chip with a program written from the first instruction of a page on.
class Chip {
public:
  explicit Chip(Tms1000Model model) : model_(model), rom_(tms1000_traits(model).rom_size, 0x0F) {}

  void write(std::size_t page, std::initializer_list<std::uint8_t> code) {
    std::uint16_t counter = 0;
    for (const std::uint8_t opcode : code) {
      rom_[page * 64 + counter] = opcode;
      counter = after(counter);
    }
  }
  void start() {
    const auto outputs = bytes_of(kPlainOutputs);
    Tms1000Files files;
    files.rom = rom_;
    files.output_array = outputs;
    program_ = std::make_unique<Tms1000Program>(model_, files);
    cpu = std::make_unique<Tms1000<Pins>>(pins, *program_);
    cpu->power_on();
  }
  void run(int instructions) {
    for (int count = 0; count < instructions; ++count) {
      cpu->step();
    }
  }

  Pins pins;
  std::unique_ptr<Tms1000<Pins>> cpu;

private:
  Tms1000Model model_;
  std::vector<std::uint8_t> rom_;
  std::unique_ptr<Tms1000Program> program_;
};

// An instruction's constant, which is written with its bits the other way round.
constexpr std::uint8_t with(int opcode, int constant) {
  return static_cast<std::uint8_t>(opcode | ((constant & 1) << 3) | ((constant & 2) << 1) | ((constant & 4) >> 1) |
                                   ((constant & 8) >> 3));
}

constexpr std::uint8_t kTcy = 0x40;
constexpr std::uint8_t kYnec = 0x50;
constexpr std::uint8_t kTcmiy = 0x60;
constexpr std::uint8_t kAlec = 0x70;
constexpr std::uint8_t kLdp = 0x10;

} // namespace

TEST_CASE("TMS1000: the program counter passes through a whole page", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  chip.write(15, {});
  chip.start();
  CHECK(chip.cpu->next_address() == 0x3C0); // the last page
  std::set<std::uint16_t> seen;
  for (int count = 0; count < 64; ++count) {
    seen.insert(chip.cpu->next_address());
    chip.run(1); // RETN without a call goes on in the page of the buffer, which is the same
  }
  CHECK(seen.size() == 64);
  CHECK(chip.cpu->next_address() == 0x3C0);
}

TEST_CASE("TMS1000: constants, memory and the adder", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  // LDX 2, TCY 5, TCMIY 9, TCMIY 12, TCY 5, TMA, IYC, AMAAC, TAM
  chip.write(15, {0x3D, with(kTcy, 5), with(kTcmiy, 9), with(kTcmiy, 12), with(kTcy, 5), 0x21, 0x2B, 0x25, 0x03});
  chip.start();
  chip.run(4);
  CHECK(chip.cpu->x() == 2);
  CHECK(chip.cpu->y() == 7);
  CHECK(chip.cpu->ram()[0x25] == 9);
  CHECK(chip.cpu->ram()[0x26] == 12);
  chip.run(4);
  CHECK(chip.cpu->accumulator() == 5); // 9 + 12
  CHECK(chip.cpu->status());           // and a carry
  chip.run(1);
  CHECK(chip.cpu->ram()[0x26] == 5);
}

TEST_CASE("TMS1000: the status decides the next branch and only that", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  // CLA, ALEC 0 (0 <= 0: yes), BR 20; there: TCY 3, YNEC 3 (alike: no), BR 0, KNEZ, BR 0
  chip.write(15, {0x2F, with(kAlec, 0), 0xA0});
  chip.start();
  chip.run(3);
  CHECK(chip.cpu->next_address() == 0x3E0);
  Chip other(Tms1000Model::Tms1000);
  other.write(15, {with(kTcy, 3), with(kYnec, 3), 0xA0, 0x09, 0xA0, 0x09, 0xA0});
  other.start();
  other.run(3);
  CHECK(other.cpu->next_address() != 0x3E0);
  other.run(2); // no key: no
  CHECK(other.cpu->next_address() != 0x3E0);
  other.pins.k = 4;
  other.run(2);
  CHECK(other.cpu->next_address() == 0x3E0);
}

TEST_CASE("TMS1000: a call to another page and back", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  chip.write(15, {with(kLdp, 3), 0xC0, with(kTcy, 7)});
  chip.write(3, {with(kTcy, 1), 0x0F});
  chip.start();
  chip.run(2);
  CHECK(chip.cpu->next_address() == 3 * 64);
  chip.run(1);
  CHECK(chip.cpu->y() == 1);
  chip.run(2);
  CHECK(chip.cpu->y() == 7);
  CHECK((chip.cpu->next_address() >> 6) == 15);
}

TEST_CASE("TMS1000: the outputs", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  // TCY 4, SETR, TCY 9, SETR, TYA, TDO, TCY 4, RSTR, CLO
  chip.write(15, {with(kTcy, 4), 0x0D, with(kTcy, 9), 0x0D, 0x23, 0x0A, with(kTcy, 4), 0x0C, 0x0B});
  chip.start();
  chip.run(4);
  CHECK(chip.pins.r == 0x210);
  chip.run(2);
  CHECK(chip.pins.o == 9);
  chip.run(2);
  CHECK(chip.pins.r == 0x200);
  chip.run(1);
  CHECK(chip.pins.o == 0);
  chip.cpu->reset();
  CHECK(chip.pins.r == 0);
}

TEST_CASE("TMS1000: the status latch is the fifth input of the output array", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000);
  // CLA, TCY 2, YNEA (they differ), TDO, TAY, YNEA (alike), TDO
  chip.write(15, {0x2F, with(kTcy, 2), 0x02, 0x0A, 0x24, 0x02, 0x0A});
  chip.start();
  chip.run(4);
  CHECK(chip.pins.o == 0x10);
  chip.run(3);
  CHECK(chip.pins.o == 0);
}

TEST_CASE("TMS1100: bits, eight files of memory and the second chapter", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1100);
  // LDX 5, TCY 1, SBIT 2, TBIT1 2, BR ->, ; there COMX, LDP 0, COMC, BR 0
  chip.write(15, {0x2D, with(kTcy, 1), 0x31, 0x39, 0xA0});
  chip.start();
  chip.run(3);
  CHECK(chip.cpu->x() == 5);
  CHECK(chip.cpu->ram()[0x51] == 4);
  chip.run(2);
  CHECK(chip.cpu->next_address() == 0x3E0);
  Chip far(Tms1000Model::Tms1100);
  far.write(15, {0x09, with(kLdp, 2), 0x0B, 0x80});
  far.start();
  far.run(4);
  CHECK(far.cpu->x() == 4);
  CHECK(far.cpu->next_address() == 0x400 + 2 * 64);
}

TEST_CASE("TMS1400: three calls deep, across chapters", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1400);
  // each: LDP, TPC, LDP, CALL
  chip.write(15, {with(kLdp, 1), 0x0B, with(kLdp, 0), 0xC0, with(kTcy, 1)});
  chip.write(16, {with(kLdp, 2), 0x0B, with(kLdp, 5), 0xC0, 0x0F});
  chip.write(37, {with(kLdp, 3), 0x0B, with(kLdp, 9), 0xC0, 0x0F});
  chip.write(57, {0x0F});
  chip.start();
  chip.run(4);
  CHECK(chip.cpu->next_address() == 16 * 64);
  chip.run(4);
  CHECK(chip.cpu->next_address() == 37 * 64);
  chip.run(4);
  CHECK(chip.cpu->next_address() == 57 * 64);
  chip.run(3);
  CHECK((chip.cpu->next_address() >> 6) == 15);
  chip.run(1);
  CHECK(chip.cpu->y() == 1);
}

TEST_CASE("TMS1000C: three calls deep", "[tms1000]") {
  Chip chip(Tms1000Model::Tms1000C);
  // each: LDP, CALL
  chip.write(15, {with(kLdp, 1), 0xC0, with(kTcy, 1)});
  chip.write(1, {with(kLdp, 2), 0xC0, 0x0F});
  chip.write(2, {with(kLdp, 3), 0xC0, 0x0F});
  chip.write(3, {0x0F});
  chip.start();
  for (int page = 1; page <= 3; ++page) {
    chip.run(2);
    CHECK(chip.cpu->next_address() == page * 64);
  }
  chip.run(4);
  CHECK(chip.cpu->y() == 1);
}

TEST_CASE("TMS1700: each file of the RAM ends at its eighth cell", "[tms1000]") {
  constexpr std::uint8_t kTcmiy = 0x60;
  for (const auto model : {Tms1000Model::Tms1000, Tms1000Model::Tms1700}) {
    Chip chip(model);
    chip.write(model == Tms1000Model::Tms1700 ? 7 : 15,
               {with(kTcy, 7), with(kTcmiy, 5), with(kTcmiy, 6), with(kTcy, 8), 0x22}); // TMY
    chip.start();
    chip.run(5);
    CHECK(chip.cpu->ram()[7] == 5);
    CHECK(chip.cpu->y() == (model == Tms1000Model::Tms1700 ? 0 : 6));
  }
}

TEST_CASE("TMS1100: the lines answer only while X is less than 4; the TMS1400's always do", "[tms1000]") {
  constexpr std::uint8_t kLdx7 = 0x2F;
  constexpr std::uint8_t kLdx3 = 0x2E;
  constexpr std::uint8_t kSetr = 0x0D;
  for (const auto model : {Tms1000Model::Tms1100, Tms1000Model::Tms1400}) {
    Chip chip(model);
    chip.write(15, {with(kTcy, 2), kLdx7, kSetr, with(kTcy, 5), kLdx3, kSetr});
    chip.start();
    chip.run(3);
    CHECK(chip.cpu->r_lines() == (model == Tms1000Model::Tms1100 ? 0x00u : 0x04u));
    chip.run(3);
    CHECK((chip.cpu->r_lines() & 0x20) != 0);
  }
}

TEST_CASE("TMS1200: thirteen lines, where a TMS1000 has eleven", "[tms1000]") {
  constexpr std::uint8_t kSetr = 0x0D;
  for (const auto model : {Tms1000Model::Tms1000, Tms1000Model::Tms1200}) {
    Chip chip(model);
    chip.write(15, {with(kTcy, 12), kSetr});
    chip.start();
    chip.run(2);
    CHECK(chip.cpu->r_lines() == (model == Tms1000Model::Tms1200 ? 0x1000u : 0x0000u));
  }
}

TEST_CASE("TMS1000: outputs measured on a chip are taken as they are", "[tms1000]") {
  const std::vector<std::uint8_t> rom(0x400);
  std::vector<std::uint8_t> outputs(32);
  outputs[0] = 0x3F;
  outputs[31] = 0x81;
  Tms1000Files files;
  files.rom = rom;
  files.output_array = outputs;
  const Tms1000Program program(Tms1000Model::Tms1000, files);
  CHECK(program.output(0) == 0x3F);
  CHECK(program.output(1) == 0);
  CHECK(program.output(31) == 0x81);
}

TEST_CASE("TMS1000: names of the instructions", "[tms1000]") {
  CHECK(disassemble_tms1000(Tms1000Model::Tms1000, with(kTcy, 3)) == "TCY 3");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1000, 0x3D) == "LDX 2");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1000, 0xA0) == "BR $20");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1100, 0x31) == "SBIT 2");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1100, 0x0B) == "COMC");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1400, 0x0B) == "TPC");
  CHECK(disassemble_tms1000(Tms1000Model::Tms1670, 0x0B) == "TPC");
  CHECK(disassemble_tms1000(Tms1000Model::Tms0980, 0x0B6) == "OFF");
}

TEST_CASE("TMS1000: a program of the wrong size is refused", "[tms1000]") {
  const std::vector<std::uint8_t> rom(0x400);
  Tms1000Files files;
  files.rom = rom;
  CHECK_NOTHROW(Tms1000Program(Tms1000Model::Tms1000, files));
  CHECK_THROWS_AS(Tms1000Program(Tms1000Model::Tms1100, files), std::runtime_error);
}
