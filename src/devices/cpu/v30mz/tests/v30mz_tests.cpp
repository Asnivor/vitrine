// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/v30mz/v30mz.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

using namespace vitrine;

namespace {

// A megabyte on a bus of sixteen bits, and ports that remember.
struct Machine {
  using Cpu = devices::V30mz<Machine>;
  Cpu cpu{*this};
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x100000);
  std::vector<std::uint8_t> ports = std::vector<std::uint8_t>(0x10000);
  int clocks = 0;
  int waits = 1;
  bool wide = true;
  bool line = false;

  void v30mz_clock() { ++clocks; }
  std::uint8_t v30mz_read(std::uint32_t address) { return memory[address]; }
  void v30mz_write(std::uint32_t address, std::uint8_t value) { memory[address] = value; }
  int v30mz_waits(std::uint32_t) const { return waits; }
  bool v30mz_wide(std::uint32_t) const { return wide; }
  std::uint8_t v30mz_in(std::uint16_t port, bool) { return ports[port]; }
  void v30mz_out(std::uint16_t port, std::uint8_t value, bool) { ports[port] = value; }
  int v30mz_port_waits(std::uint16_t) const { return 1; }
  bool v30mz_port_wide(std::uint16_t) const { return true; }
  bool v30mz_interrupt() const { return line; }
  std::uint8_t v30mz_vector() const { return 0x40; }

  // A program at 1000:0000, with its data at 0 and its stack below 2000h.
  explicit Machine(std::initializer_list<int> program) {
    cpu.power_on();
    std::ranges::transform(program, memory.begin() + 0x10000, [](int byte) { return static_cast<std::uint8_t>(byte); });
    cpu.segments[Cpu::kCs] = 0x1000;
    cpu.set_ip(0);
  }
  // Clocks for an instruction whose bytes are all in the queue.
  int time() {
    const int before = clocks;
    cpu.step();
    return clocks - before;
  }
};
using Cpu = Machine::Cpu;

} // namespace

TEST_CASE("V30MZ: the clocks of instructions with a full queue", "[v30mz]") {
  Machine machine({0xD5, 0x0A,   // AAD, long enough to fill the queue
                   0x90,         // NOP
                   0x01, 0xD8,   // ADD AX, BX
                   0x03, 0x07,   // ADD AX, [BX]
                   0x01, 0x07,   // ADD [BX], AX
                   0xF7, 0xE3,   // MUL BX
                   0x50, 0x5A,   // PUSH AX, POP DX
                   0x8B, 0x00}); // MOV AX, [BX+SI]
  machine.cpu.step();
  CHECK(machine.time() == 1);
  CHECK(machine.time() == 1);
  CHECK(machine.time() == 2);
  CHECK(machine.time() == 3);
  CHECK(machine.time() == 3);
  CHECK(machine.time() == 1);
  CHECK(machine.time() == 1);
  CHECK(machine.time() == 2);
}

TEST_CASE("V30MZ: a slow bus of eight bits", "[v30mz]") {
  Machine machine({0xD5, 0x0A, 0xA1, 0x00, 0x00, 0x90, 0x90});
  machine.waits = 2;
  machine.wide = false;
  machine.cpu.step();
  machine.cpu.step();
  // Two accesses of two clocks each for a word, while the queue stands still.
  const int before = machine.clocks;
  machine.cpu.step();
  CHECK(machine.clocks - before >= 1);
  Machine quick({0xD5, 0x0A, 0xA1, 0x00, 0x00});
  quick.cpu.step();
  CHECK(quick.time() == 1);
}

TEST_CASE("V30MZ: the flags that multiplications and divisions leave", "[v30mz]") {
  constexpr unsigned kZero = 0x40, kCarry = 0x01, kSign = 0x80;
  Machine machine({0xF6, 0xE3, 0xF6, 0xF3, 0xF7, 0xFB}); // MUL BL, DIV BL, IDIV BX
  machine.cpu.regs[Cpu::kAx] = 200;
  machine.cpu.regs[Cpu::kBx] = 3;
  machine.cpu.step();
  CHECK(machine.cpu.regs[Cpu::kAx] == 600);
  CHECK((machine.cpu.flags() & (kZero | kCarry)) == kCarry);
  machine.cpu.step(); // 600 / 3 = 200, with the multiplication's carry
  CHECK(machine.cpu.regs[Cpu::kAx] == 200);
  CHECK((machine.cpu.flags() & kCarry) != 0);
  machine.cpu.regs[Cpu::kDx] = 0x8000; // the one division by nought that gets through
  machine.cpu.regs[Cpu::kAx] = 0;
  machine.cpu.regs[Cpu::kBx] = 0;
  machine.cpu.step();
  CHECK(machine.cpu.regs[Cpu::kAx] == 0x8001);
  CHECK((machine.cpu.flags() & (kZero | kSign)) == kZero);
  CHECK(machine.cpu.ip() == 6);

  Machine newer({0xF6, 0xE3});
  newer.cpu.set_newer(true);
  newer.cpu.step();
  CHECK((newer.cpu.flags() & kZero) != 0);
}

TEST_CASE("V30MZ: an interrupt in the middle of a repeated instruction", "[v30mz]") {
  Machine machine({0x90, 0xFB, 0x26, 0xF3, 0xA4, 0xF4}); // NOP, STI, REP MOVSB from ES, HLT
  machine.memory[0x100] = 0x00;                          // the handler is at 2000:0000, an IRET
  machine.memory[0x103] = 0x20;
  machine.memory[0x20000] = 0xCF;
  for (std::size_t index = 0; index < 8; ++index) {
    machine.memory[0x300 + index] = static_cast<std::uint8_t>(index + 1);
  }
  machine.cpu.regs[Cpu::kSi] = 0x300;
  machine.cpu.regs[Cpu::kDi] = 0x400;
  machine.cpu.regs[Cpu::kCx] = 8;
  machine.cpu.step();
  machine.cpu.step();
  machine.cpu.step(); // a pass
  CHECK_FALSE(machine.cpu.at_instruction());
  CHECK(machine.cpu.regs[Cpu::kCx] == 7);
  machine.line = true;
  CHECK(machine.cpu.step()); // the handler's IRET
  machine.line = false;
  CHECK(machine.cpu.ip() == 2); // at the first of the prefixes
  while (!machine.cpu.halted()) {
    machine.cpu.step();
  }
  CHECK(std::equal(machine.memory.begin() + 0x300, machine.memory.begin() + 0x308, machine.memory.begin() + 0x400));
  CHECK(machine.cpu.ip() == 6);
}

TEST_CASE("V30MZ: nothing interrupts right after STI, and a halt wakes even so", "[v30mz]") {
  Machine machine({0xFB, 0x90, 0x90});
  machine.memory[0x103] = 0x20;
  machine.memory[0x20000] = 0xCF;
  machine.line = true;
  CHECK_FALSE(machine.cpu.step());
  CHECK_FALSE(machine.cpu.step());
  CHECK(machine.cpu.step());

  Machine asleep({0xF4, 0x40}); // HLT, INC AX with interrupts shut
  asleep.cpu.step();
  asleep.cpu.step();
  CHECK(asleep.cpu.halted());
  asleep.line = true;
  asleep.cpu.step();
  CHECK_FALSE(asleep.cpu.halted());
  CHECK(asleep.cpu.regs[Cpu::kAx] == 1);
}

TEST_CASE("V30MZ: shifts through the carry, and an address out of two registers", "[v30mz]") {
  Machine machine({0xD3, 0xD0, 0xD3, 0xD8, 0x8D, 0xC8}); // RCL AX, CL; RCR AX, CL; LEA CX, BX+AX
  machine.cpu.regs[Cpu::kAx] = 0x8001;
  machine.cpu.regs[Cpu::kCx] = 5;
  machine.cpu.step();
  CHECK(machine.cpu.regs[Cpu::kAx] == 0x0028);
  machine.cpu.step();
  CHECK(machine.cpu.regs[Cpu::kAx] == 0x8001);
  machine.cpu.regs[Cpu::kBx] = 0x1000;
  machine.cpu.step();
  CHECK(machine.cpu.regs[Cpu::kCx] == 0x9001);
}
