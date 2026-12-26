// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Capricorn's instructions, addressing, flags, times and interrupt against HP's Assembler ROM manual, and its
// disassembler.

#include "devices/cpu/capricorn/capricorn.h"
#include "devices/cpu/capricorn/capricorn_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::Capricorn;
using vitrine::devices::disassemble_capricorn;

constexpr std::uint16_t kProgram = 0x0100;
constexpr std::uint16_t kChip = 0xFF0B; // a peripheral's register, which takes a burst at one address

struct Bus;
using Cpu = Capricorn<Bus>;

struct Bus {
  std::array<std::uint8_t, 65536> memory{};
  Cpu* cpu = nullptr;
  std::uint8_t vector = 0x10;
  int interrupts = 0;
  std::vector<std::pair<int, std::uint8_t>> chip_writes; // which byte of its burst, and the byte

  int address_reads = 0; // bursts that fetched an address
  int bursts = 0;
  std::uint8_t last_opcode = 0;

  void instruction_start(std::uint16_t /*pc*/, bool interrupt) { interrupts += interrupt ? 1 : 0; }
  void opcode_fetched(std::uint8_t opcode) { last_opcode = opcode; }
  void burst_start(bool address_read) {
    ++bursts;
    address_reads += address_read ? 1 : 0;
  }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address == kChip) {
      chip_writes.emplace_back(cpu->flatten_burst(), value);
      return;
    }
    memory[address] = value;
  }
  std::uint8_t interrupt_vector() { return vector; }
};

// A program at 0100h, which the reset vector points at.
struct Machine {
  Bus bus;
  Cpu cpu{bus};

  Machine(std::initializer_list<std::uint8_t> program) {
    bus.cpu = &cpu;
    bus.memory[0] = static_cast<std::uint8_t>(kProgram & 0xFF);
    bus.memory[1] = static_cast<std::uint8_t>(kProgram >> 8);
    std::copy(program.begin(), program.end(), bus.memory.begin() + kProgram);
    cpu.reset();
  }
  int run(int instructions) {
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step();
    }
    return cycles;
  }
  [[nodiscard]] bool flag(std::uint16_t mask) const { return (cpu.flags & mask) != 0; }
};

std::string text_of(std::initializer_list<std::uint8_t> bytes, std::uint16_t address = kProgram, int drp = -1) {
  const std::vector<std::uint8_t> code(bytes);
  const auto instruction = disassemble_capricorn(
      address,
      [&](std::uint16_t at) {
        const auto offset = static_cast<std::size_t>(static_cast<std::uint16_t>(at - address));
        return offset < code.size() ? code[offset] : std::uint8_t{0};
      },
      drp);
  CHECK(instruction.length == static_cast<int>(code.size()));
  return instruction.text;
}

} // namespace

TEST_CASE("Capricorn: reset takes the vector at 0", "[capricorn]") {
  Machine machine({0x9C});
  CHECK(machine.cpu.pc() == kProgram);
  CHECK(machine.run(1) == 2);
  CHECK(machine.cpu.E == 1);
  CHECK(machine.cpu.pc() == kProgram + 1);
}

TEST_CASE("Capricorn: a byte loaded and added, with its flags", "[capricorn]") {
  // DRP R20; LDB =7F; ARP R22; DRP R22; LDB =01; DRP R20; ADB R20,R22
  Machine machine({0x50, 0xA8, 0x7F, 0x12, 0x52, 0xA8, 0x01, 0x50, 0xC2});
  CHECK(machine.run(7) == 2 + 5 + 2 + 2 + 5 + 2 + 5);
  CHECK(machine.cpu.R[020] == 0x80);
  CHECK(machine.cpu.R[022] == 0x01);
  CHECK(machine.flag(Cpu::kOverflow));
  CHECK_FALSE(machine.flag(Cpu::kCarry));
  CHECK(machine.flag(Cpu::kMsb));
  CHECK_FALSE(machine.flag(Cpu::kLsb));
  CHECK_FALSE(machine.flag(Cpu::kZero));
  CHECK(machine.flag(Cpu::kRightZero));
  CHECK_FALSE(machine.flag(Cpu::kLeftZero));
}

TEST_CASE("Capricorn: eight bytes at once from R40, in decimal", "[capricorn]") {
  // BCD; DRP R40; LDM =0999999999999999; ARP R50; DRP R50; LDM =1; DRP R40; ADM R40,R50
  Machine machine({0x99, 0x60, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x09, 0x28,
                   0x68, 0xA9, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0xC3});
  const int cycles = machine.run(8);
  CHECK(cycles == 4 + 2 + 12 + 2 + 2 + 12 + 2 + 12);
  const std::array<std::uint8_t, 8> sum{0, 0, 0, 0, 0, 0, 0, 0x10};
  CHECK(std::equal(sum.begin(), sum.end(), machine.cpu.R.begin() + 040));
  CHECK_FALSE(machine.flag(Cpu::kCarry));
  CHECK_FALSE(machine.flag(Cpu::kZero));
  CHECK(machine.flag(Cpu::kRightZero));      // of the lowest byte
  CHECK_FALSE(machine.flag(Cpu::kLeftZero)); // of the highest
  CHECK(machine.cpu.pc() == kProgram + 24);
}

TEST_CASE("Capricorn: a pair below R40 is two bytes, and a subtraction borrows", "[capricorn]") {
  // DRP R20; LDM =0100; ARP R22; DRP R22; LDM =0001; DRP R20; SBM R20,R22; CMM R20,R22
  Machine machine({0x50, 0xA9, 0x00, 0x01, 0x12, 0x52, 0xA9, 0x01, 0x00, 0x50, 0xC5, 0xC1});
  machine.run(7);
  CHECK(machine.cpu.R[020] == 0xFF);
  CHECK(machine.cpu.R[021] == 0x00);
  CHECK(machine.flag(Cpu::kCarry)); // no borrow
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0xFF); // CM keeps the flags only
  CHECK(machine.flag(Cpu::kCarry));
  CHECK_FALSE(machine.flag(Cpu::kZero));
}

TEST_CASE("Capricorn: JSB and RTN, on a stack that grows upwards", "[capricorn]") {
  // DRP R6; LDM =8000; JSB =0200; ICE      0200: ICE; RTN
  Machine machine({0x46, 0xA9, 0x00, 0x80, 0xCE, 0x00, 0x02, 0x9C});
  machine.bus.memory[0x200] = 0x9C;
  machine.bus.memory[0x201] = 0x9E;
  CHECK(machine.run(3) == 2 + 6 + 9);
  CHECK(machine.cpu.pc() == 0x200);
  CHECK(machine.cpu.sp() == 0x8002);
  CHECK(machine.bus.memory[0x8000] == 0x07);
  CHECK(machine.bus.memory[0x8001] == 0x01);
  CHECK(machine.run(2) == 2 + 5);
  CHECK(machine.cpu.pc() == kProgram + 7);
  CHECK(machine.cpu.sp() == 0x8000);
  machine.run(1);
  CHECK(machine.cpu.E == 2);
}

TEST_CASE("Capricorn: an indexed subroutine and an indexed load", "[capricorn]") {
  // DRP R6; LDM =8000; ARP R22; DRP R22; LDM =0010; JSB XR22,01F0; DRP R20; LDBD R20,XR22,02F0
  Machine machine({0x46, 0xA9, 0x00, 0x80, 0x12, 0x52, 0xA9, 0x10, 0x00, 0xC6, 0xF0, 0x01, 0x50, 0xB4, 0xF0, 0x02});
  machine.bus.memory[0x200] = 0x9E;
  machine.bus.memory[0x300] = 0x5A;
  machine.run(6);
  CHECK(machine.cpu.pc() == 0x200);
  machine.run(3);
  CHECK(machine.cpu.R[020] == 0x5A);
  CHECK(machine.cpu.R[2] == 0x00); // the sum stays in R2/R3
  CHECK(machine.cpu.R[3] == 0x03);
}

TEST_CASE("Capricorn: relative jumps on E", "[capricorn]") {
  // CLE; JEZ +2; ICE; ICE; JEN -2
  Machine machine({0x9D, 0xF9, 0x02, 0x9C, 0x9C, 0xF8, 0xFE});
  CHECK(machine.run(2) == 2 + 5);
  CHECK(machine.cpu.pc() == kProgram + 5);
  CHECK(machine.run(1) == 4); // not taken
  CHECK(machine.cpu.pc() == kProgram + 7);
}

TEST_CASE("Capricorn: the address register's stack", "[capricorn]") {
  // ARP R22; DRP R22; LDM =9000; DRP R20; LDB =5A; PUBD R20,+R22; CLB R20; POBD R20,-R22
  Machine machine({0x12, 0x52, 0xA9, 0x00, 0x90, 0x50, 0xA8, 0x5A, 0xE4, 0x92, 0xE2});
  machine.run(6);
  CHECK(machine.bus.memory[0x9000] == 0x5A);
  CHECK(machine.cpu.R[022] == 0x01);
  CHECK(machine.cpu.R[023] == 0x90);
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0x00);
  CHECK(machine.flag(Cpu::kZero));
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0x5A);
  CHECK(machine.cpu.R[022] == 0x00);
}

TEST_CASE("Capricorn: an interrupt pushes the address and takes its vector", "[capricorn]") {
  // DRP R6; LDM =8000; ICE; ICE       0300: CLE; RTN
  Machine machine({0x46, 0xA9, 0x00, 0x80, 0x9C, 0x9C});
  machine.bus.memory[0x10] = 0x00;
  machine.bus.memory[0x11] = 0x03;
  machine.bus.memory[0x300] = 0x9D;
  machine.bus.memory[0x301] = 0x9E;
  machine.run(3);
  machine.cpu.set_irl(true);
  CHECK(machine.run(1) == 9);
  machine.cpu.set_irl(false);
  CHECK(machine.cpu.pc() == 0x300);
  CHECK(machine.bus.memory[0x8000] == 0x05);
  CHECK(machine.bus.memory[0x8001] == 0x01);
  machine.run(2);
  CHECK(machine.bus.interrupts == 1);
  CHECK(machine.cpu.E == 0);
  CHECK(machine.cpu.pc() == kProgram + 5);
}

TEST_CASE("Capricorn: a burst counts up in memory and stays put in a chip", "[capricorn]") {
  // DRP R44; LDM =11223344; STMD R44,=FF0B; STMD R44,=9000
  Machine machine({0x64, 0xA9, 0x11, 0x22, 0x33, 0x44, 0xB3, 0x0B, 0xFF, 0xB3, 0x00, 0x90});
  machine.run(4);
  REQUIRE(machine.bus.chip_writes.size() == 4);
  for (int index = 0; index < 4; ++index) {
    CHECK(machine.bus.chip_writes[static_cast<std::size_t>(index)].first == index);
    CHECK(machine.bus.chip_writes[static_cast<std::size_t>(index)].second == 0x11 * (index + 1));
    CHECK(machine.bus.memory[static_cast<std::size_t>(0x9000 + index)] == 0x11 * (index + 1));
  }
}

TEST_CASE("Capricorn: the bus hears the opcodes and which bursts fetch an address", "[capricorn]") {
  // DRP R20; LDBI R20,=9000 (the pointer at 9000 is 9100); LDBD R20,XR22,0000
  Machine machine({0x50, 0xB8, 0x00, 0x90, 0xB4, 0x00, 0x00});
  machine.bus.memory[0x9001] = 0x91;
  machine.bus.memory[0x9100] = 0x77;
  machine.run(1);
  CHECK(machine.bus.last_opcode == 0x50);
  machine.bus.bursts = 0;
  machine.bus.address_reads = 0;
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0x77);
  CHECK(machine.bus.last_opcode == 0xB8);
  CHECK(machine.bus.bursts == 4); // the opcode, the literal, the pointer, the byte
  CHECK(machine.bus.address_reads == 2);
  machine.bus.bursts = 0;
  machine.bus.address_reads = 0;
  machine.run(1);
  CHECK(machine.bus.bursts == 3);        // the opcode, the base, the byte
  CHECK(machine.bus.address_reads == 0); // an index's base is no address read
}

TEST_CASE("Capricorn: decimal shifts pass a digit through E", "[capricorn]") {
  // BCD; DRP R20; LDB =12; CLE; ELB; ERB; ICE; LLB
  Machine machine({0x99, 0x50, 0xA8, 0x12, 0x9D, 0x80, 0x82, 0x9C, 0x84});
  machine.run(5);
  CHECK(machine.cpu.R[020] == 0x20);
  CHECK(machine.cpu.E == 1);
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0x12);
  CHECK(machine.cpu.E == 0);
  machine.run(2);
  CHECK(machine.cpu.R[020] == 0x20); // LL shifts a zero in, whatever E was
  CHECK(machine.cpu.E == 1);
}

TEST_CASE("Capricorn: binary shifts go through the carry", "[capricorn]") {
  // DRP R20; LDM =8001; LLM; ELM; DRP R21; ERM
  Machine machine({0x50, 0xA9, 0x01, 0x80, 0x85, 0x81, 0x51, 0x83});
  machine.run(3);
  CHECK(machine.cpu.R[020] == 0x02);
  CHECK(machine.cpu.R[021] == 0x00);
  CHECK(machine.flag(Cpu::kCarry));
  machine.run(1);
  CHECK(machine.cpu.R[020] == 0x05);
  CHECK_FALSE(machine.flag(Cpu::kCarry));
  machine.run(2); // a right shift starts at the high byte, which DRP must name
  CHECK(machine.cpu.R[020] == 0x02);
  CHECK(machine.flag(Cpu::kCarry));
}

TEST_CASE("Capricorn: SAD and PAD keep the pointers and the flags", "[capricorn]") {
  // DRP R6; LDM =8000; BCD; ARP R22; DRP R20; SAD; BIN; ARP R5; DRP R5; PAD
  Machine machine({0x46, 0xA9, 0x00, 0x80, 0x99, 0x12, 0x50, 0x9A, 0x98, 0x05, 0x45, 0x9F});
  machine.run(6);
  CHECK(machine.cpu.sp() == 0x8003);
  machine.run(4);
  CHECK(machine.cpu.ARP == 022);
  CHECK(machine.cpu.DRP == 020);
  CHECK(machine.flag(Cpu::kDecimal));
  CHECK(machine.cpu.sp() == 0x8000);
}

TEST_CASE("Capricorn: the disassembler", "[capricorn]") {
  CHECK(text_of({0x50}) == "DRP R20");
  CHECK(text_of({0x01}) == "ARP R*");
  CHECK(text_of({0xA9, 0x00, 0x80}) == "LDM DR,=00,80");
  CHECK(text_of({0xA9, 1, 2, 3, 4, 5, 6, 7, 8}, kProgram, 040) == "LDM DR,=01,02,03,04,05,06,07,08");
  CHECK(text_of({0xA8, 0x7F}) == "LDB DR,=7F");
  CHECK(text_of({0xB3, 0x0B, 0xFF}) == "STMD DR,=FF0Bh");
  CHECK(text_of({0xBD, 0x34, 0x12}) == "LDMI DR,XAR,1234h");
  CHECK(text_of({0xCE, 0x00, 0x02}) == "JSB =0200h");
  CHECK(text_of({0xC6, 0xF0, 0x01}) == "JSB XAR,01F0h");
  CHECK(text_of({0xF9, 0x02}, 0x0101) == "JEZ 0105h");
  CHECK(text_of({0xF8, 0xFE}, 0x0105) == "JEN 0105h");
  CHECK(text_of({0xE6}) == "PUBD DR,-AR");
  CHECK(text_of({0xE9}) == "POMI DR,+AR");
  CHECK(text_of({0xC2}) == "ADB DR,AR");
  CHECK(text_of({0xDD}) == "SBMD DR,AR");
  CHECK(text_of({0xC8, 0x20}) == "CMB DR,=20");
  CHECK(text_of({0xD7, 0x00, 0x90}) == "ANMD DR,=9000h");
  CHECK(text_of({0x94}) == "ORB DR,AR");
  CHECK(text_of({0x93}) == "CLM DR");
  CHECK(text_of({0x9E}) == "RTN");
}
