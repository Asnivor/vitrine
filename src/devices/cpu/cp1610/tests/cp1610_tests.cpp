// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CP1610's instructions, flags, addressing, times and interrupt, and its disassembler.

#include "devices/cpu/cp1610/cp1610.h"
#include "devices/cpu/cp1610/cp1610_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using vitrine::devices::Cp1610;
using vitrine::devices::disassemble_cp1610;

struct Bus {
  std::vector<std::uint16_t> memory = std::vector<std::uint16_t>(65536);
  int external = 0; // the EBCA lines that EBCI is joined to
  bool request = false;
  int interrupts = 0;
  int terminated = 0;

  void instruction_start(std::uint16_t /*pc*/, bool interrupt) { interrupts += interrupt ? 1 : 0; }
  std::uint16_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint16_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint16_t value) { memory[address] = value; }
  [[nodiscard]] bool external_branch(int condition) const { return (condition & external) != 0; }
  [[nodiscard]] std::uint16_t start_address() const { return 0x1000; }
  [[nodiscard]] bool interrupt_request() const { return request; }
  std::uint16_t interrupt_address() {
    request = false;
    return 0x1004;
  }
  void terminate_interrupt() { ++terminated; }
};

struct Machine {
  Bus bus;
  Cp1610<Bus> cpu{bus};

  Machine() { cpu.power_on(); }
  int run(std::initializer_list<std::uint16_t> code, int instructions = 1, std::uint16_t address = 0x5000) {
    std::copy(code.begin(), code.end(), bus.memory.begin() + address);
    cpu.R[7] = address;
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step();
    }
    return cycles;
  }
  [[nodiscard]] std::string flags() const {
    return std::string(cpu.FlagS ? "S" : "-") + (cpu.FlagZ ? "Z" : "-") + (cpu.FlagO ? "O" : "-") +
           (cpu.FlagC ? "C" : "-");
  }
};

} // namespace

TEST_CASE("CP1610: it starts where the machine says", "[cp1610]") {
  Machine machine;
  CHECK(machine.cpu.R[7] == 0x1000);
  CHECK_FALSE(machine.cpu.FlagI);
}

TEST_CASE("CP1610: arithmetic between registers and its flags", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  r[1] = 0x7FFF;
  r[2] = 1;
  CHECK(machine.run({0x0D1}) == 6); // ADDR R2,R1
  CHECK(r[1] == 0x8000);
  CHECK(machine.flags() == "S-O-");
  CHECK(machine.run({0x0C9}) == 6); // ADDR R1,R1
  CHECK(r[1] == 0);
  CHECK(machine.flags() == "-ZOC");
  r[1] = 5;
  r[2] = 7;
  machine.run({0x111}); // SUBR R2,R1
  CHECK(r[1] == 0xFFFE);
  CHECK(machine.flags() == "S---");
  machine.run({0x149}); // CMPR R1,R1
  CHECK(r[1] == 0xFFFE);
  CHECK(machine.flags() == "-Z-C");
  r[3] = 0x8000;
  machine.run({0x023}); // NEGR R3
  CHECK(r[3] == 0x8000);
  CHECK(machine.flags() == "S-O-");
  r[3] = 0;
  machine.run({0x023});
  CHECK(machine.flags() == "-Z-C");
  r[3] = 0xFFFF;
  machine.run({0x02B}); // ADCR R3
  CHECK(r[3] == 0);
  CHECK(machine.flags() == "-Z-C");
  machine.run({0x013}); // DECR R3: the carry stays
  CHECK(r[3] == 0xFFFF);
  CHECK(machine.flags() == "S--C");
  r[2] = 0x0F0F;
  machine.run({0x193}); // ANDR R2,R3
  CHECK(r[3] == 0x0F0F);
  machine.run({0x1DB}); // CLRR R3
  CHECK(r[3] == 0);
  CHECK(machine.flags() == "-Z-C");
}

TEST_CASE("CP1610: moves between registers", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  r[1] = 0x8001;
  CHECK(machine.run({0x08A}) == 6); // MOVR R1,R2
  CHECK(r[2] == 0x8001);
  CHECK(machine.flags() == "S---");
  CHECK(machine.run({0x08E}) == 7); // MOVR R1,R6
  CHECK(machine.run({0x08F}) == 7); // JR R1
  CHECK(r[7] == 0x8001);
  machine.cpu.set_status(0xA0);
  machine.run({0x030}); // GSWD R0
  CHECK(r[0] == 0xA0A0);
  r[1] = 0x1250;
  machine.run({0x039}); // RSWD R1
  CHECK(machine.flags() == "-Z-C");
}

TEST_CASE("CP1610: shifts, by one place and by two", "[cp1610]") {
  struct Case {
    std::uint16_t opcode;
    std::uint16_t before;
    std::uint8_t status;
    std::uint16_t after;
    const char* flags;
  };
  static constexpr std::uint8_t kCarry = 0x10;
  static constexpr std::uint8_t kOverflow = 0x20;
  static constexpr std::array<Case, 16> kCases = {{
      {0x040, 0x1280, 0, 0x8012, "----"},         // SWAP: the sign is the lower byte's
      {0x044, 0x1280, 0, 0x8080, "S---"},         // SWAP,2
      {0x048, 0xC001, 0, 0x8002, "S---"},         // SLL
      {0x04C, 0xC001, 0, 0x0004, "----"},         // SLL,2
      {0x050, 0x8000, kCarry, 0x0001, "---C"},    // RLC
      {0x054, 0x4001, kCarry, 0x0006, "--O-"},    // RLC,2
      {0x058, 0x8001, 0, 0x0002, "---C"},         // SLLC
      {0x05C, 0xC001, 0, 0x0004, "--OC"},         // SLLC,2
      {0x060, 0x8101, 0, 0x4080, "S---"},         // SLR
      {0x064, 0x8003, 0, 0x2000, "----"},         // SLR,2
      {0x068, 0x8000, 0, 0xC000, "----"},         // SAR
      {0x06C, 0x8000, 0, 0xE000, "----"},         // SAR,2
      {0x070, 0x0001, kCarry, 0x8000, "---C"},    // RRC
      {0x074, 0x0002, kOverflow, 0x8000, "--O-"}, // RRC,2
      {0x078, 0x8001, 0, 0xC000, "---C"},         // SARC
      {0x07C, 0x0003, 0, 0x0000, "-ZOC"},         // SARC,2
  }};
  for (const Case& test : kCases) {
    INFO("opcode " << test.opcode);
    Machine machine;
    machine.cpu.R[0] = test.before;
    machine.cpu.set_status(test.status);
    CHECK(machine.run({test.opcode}) == ((test.opcode & 4) != 0 ? 8 : 6));
    CHECK(machine.cpu.R[0] == test.after);
    CHECK(machine.flags() == test.flags);
    CHECK_FALSE(machine.cpu.interruptible());
  }
}

TEST_CASE("CP1610: memory by address, by register and in the instruction", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  auto& memory = machine.bus.memory;
  memory[0x200] = 0x1234;
  memory[0x201] = 0x5678;
  CHECK(machine.run({0x281, 0x200}) == 10); // MVI 200h,R1
  CHECK(r[1] == 0x1234);
  CHECK(machine.flags() == "----");         // moves from memory leave the flags
  CHECK(machine.run({0x2B9, 0xFFFF}) == 8); // MVII
  CHECK(r[1] == 0xFFFF);
  CHECK(machine.flags() == "----");
  r[4] = 0x200;
  CHECK(machine.run({0x2A1, 0x2E1}, 2) == 16); // MVI@ R4,R1; ADD@ R4,R1
  CHECK(r[1] == 0x68AC);
  CHECK(r[4] == 0x202);
  r[3] = 0x200;
  machine.run({0x299}); // MVI@ R3,R1
  CHECK(r[3] == 0x200);
  CHECK(machine.run({0x241, 0x300}) == 11); // MVO R1,300h
  CHECK(memory[0x300] == 0x1234);
  CHECK_FALSE(machine.cpu.interruptible());
  r[5] = 0x310;
  CHECK(machine.run({0x269}) == 9); // MVO@ R1,R5
  CHECK(memory[0x310] == 0x1234);
  CHECK(r[5] == 0x311);
  CHECK(machine.run({0x379, 0x1234}) == 8); // CMPI
  CHECK(machine.flags() == "-Z-C");
}

TEST_CASE("CP1610: the stack counts up", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  r[6] = 0x2F0;
  r[1] = 0xABCD;
  CHECK(machine.run({0x271}) == 9); // PSHR R1
  CHECK(machine.bus.memory[0x2F0] == 0xABCD);
  CHECK(r[6] == 0x2F1);
  CHECK(machine.run({0x2B2}) == 11); // PULR R2
  CHECK(r[2] == 0xABCD);
  CHECK(r[6] == 0x2F0);
}

TEST_CASE("CP1610: SDBD makes an operand of two bytes", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  CHECK(machine.run({0x001, 0x2BC, 0x034, 0x012}, 2) == 14); // SDBD; MVII #1234h,R4
  CHECK(r[4] == 0x1234);
  CHECK(r[7] == 0x5004);
  machine.bus.memory[0x200] = 0xFF78;
  machine.bus.memory[0x201] = 0xFF56;
  r[4] = 0x200;
  CHECK(machine.run({0x001, 0x2A1}, 2) == 14);
  CHECK(r[1] == 0x5678);
  CHECK(r[4] == 0x202);
  r[2] = 0x200;
  machine.run({0x001, 0x291}, 2);
  CHECK(r[1] == 0x7878);
  machine.run({0x291}); // for one instruction only
  CHECK(r[1] == 0xFF78);
}

TEST_CASE("CP1610: branches and jumps", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  CHECK(machine.run({0x200, 0x010}) == 9); // B
  CHECK(r[7] == 0x5012);
  CHECK(machine.run({0x220, 0x001}) == 9); // B backwards: to itself
  CHECK(r[7] == 0x5000);
  CHECK(machine.run({0x208, 0x010}) == 7); // NOPP
  CHECK(r[7] == 0x5002);
  machine.cpu.set_status(0x80); // the sign alone: less than
  CHECK(machine.run({0x205, 0x010}) == 9);
  CHECK(machine.run({0x20D, 0x010}) == 7);
  CHECK(machine.run({0x206, 0x010}) == 9);
  CHECK(machine.run({0x20B, 0x010}) == 9);
  CHECK(machine.run({0x207, 0x010}) == 9);
  machine.bus.external = 2;
  CHECK(machine.run({0x212, 0x010}) == 9); // BEXT
  CHECK(machine.run({0x211, 0x010}) == 7);
  CHECK(machine.run({0x004, 0x112, 0x034}) == 12); // JSRD R5,1034h
  CHECK(r[7] == 0x1034);
  CHECK(r[5] == 0x5003);
  CHECK(machine.run({0x004, 0x311, 0x034}) == 12); // JE 1034h
  CHECK(machine.cpu.FlagI);
}

TEST_CASE("CP1610: an interrupt waits for an instruction that lets it in", "[cp1610]") {
  Machine machine;
  auto& r = machine.cpu.R;
  r[6] = 0x2F0;
  machine.bus.memory[0x1004] = 0x2B7; // PULR R7
  machine.bus.request = true;
  CHECK(machine.run({0x034, 0x002, 0x048, 0x034, 0x034}, 4) == 22); // NOP; EIS; SLL; NOP
  CHECK(r[7] == 0x5004);
  CHECK(machine.cpu.step() == 7);
  CHECK(r[7] == 0x1004);
  CHECK(machine.bus.memory[0x2F0] == 0x5004);
  CHECK(machine.bus.interrupts == 0);
  machine.cpu.step();
  CHECK(machine.bus.interrupts == 1);
  CHECK(r[7] == 0x5004);
  machine.run({0x005}); // TCI
  CHECK(machine.bus.terminated == 1);
  machine.run({0x000}, 3); // HLT
  CHECK(machine.cpu.Halted);
  CHECK(r[7] == 0x5001);
}

TEST_CASE("CP1610: the disassembler", "[cp1610]") {
  std::vector<std::uint16_t> memory(65536);
  const auto text = [&](std::initializer_list<std::uint16_t> code) {
    std::copy(code.begin(), code.end(), memory.begin() + 0x5000);
    const auto line = disassemble_cp1610(0x5000, [&](std::uint16_t address) { return memory[address]; });
    return line.text + "/" + std::to_string(line.length);
  };
  CHECK(text({0x001}) == "SDBD/1");
  CHECK(text({0x004, 0x112, 0x034}) == "JSRD R5,1034h/3");
  CHECK(text({0x004, 0x311, 0x034}) == "JE 1034h/3");
  CHECK(text({0x034}) == "NOP/1");
  CHECK(text({0x044}) == "SWAP R0,2/1");
  CHECK(text({0x08F}) == "JR R1/1");
  CHECK(text({0x089}) == "TSTR R1/1");
  CHECK(text({0x0D1}) == "ADDR R2,R1/1");
  CHECK(text({0x1DB}) == "CLRR R3/1");
  CHECK(text({0x204, 0x010}) == "BEQ 5012h/2");
  CHECK(text({0x220, 0x001}) == "B 5000h/2");
  CHECK(text({0x241, 0x300}) == "MVO R1,0300h/2");
  CHECK(text({0x271}) == "PSHR R1/1");
  CHECK(text({0x2B9, 0x012}) == "MVII #0012h,R1/2");
  CHECK(text({0x2E1}) == "ADD@ R4,R1/1");
  memory[0x4FFF] = 1;
  CHECK(text({0x2BC, 0x034, 0x012}) == "MVII #1234h,R4/3");
}
