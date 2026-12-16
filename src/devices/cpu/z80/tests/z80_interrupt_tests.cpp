// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The interrupt acknowledge in mode 0. An idle bus (FF) must stay exactly IM 1's response; a driven bus executes
// the byte the device supplies, with the acknowledge two T-states longer than a normal M1 (Zilog's Z80 user
// manual, "Mode 0"; MAME z80.cpp take_interrupt). Timings are counted from the acknowledge's IORQ (its T3) to the
// next opcode fetch's (also at T3), which is the length of the whole response.

#include "devices/cpu/z80/z80.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::uint8_t data_bus = 0xFF;
  int bus_reads = 0;
  std::int64_t* cycles = nullptr;
  std::int64_t acknowledged_at = -1;
  std::vector<std::pair<std::uint16_t, std::int64_t>> fetches;
  std::vector<std::uint16_t> reads;
};

struct Link {
  Bus* bus;
  std::uint8_t FetchMemory(std::uint16_t address) { return bus->memory[address]; }
  std::uint8_t ReadMemory(std::uint16_t address) {
    bus->reads.push_back(address);
    return bus->memory[address];
  }
  void WriteMemory(std::uint16_t address, std::uint8_t value) { bus->memory[address] = value; }
  std::uint8_t ReadHardware(std::uint16_t) { return 0xFF; }
  void WriteHardware(std::uint16_t, std::uint8_t) {}
  std::uint8_t FetchDB() {
    ++bus->bus_reads;
    return bus->data_bus;
  }
  void OnExecFetch(std::uint16_t address) { bus->fetches.emplace_back(address, *bus->cycles); }
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() { bus->acknowledged_at = *bus->cycles; }
};

using Cpu = vitrine::devices::Z80<Link>;

constexpr std::uint16_t kProgram = 0x1000;
constexpr std::uint16_t kStack = 0x8000;

struct Result {
  std::uint16_t next_fetch;
  std::int64_t response_cycles;
  std::uint16_t sp;
  std::uint16_t memptr;
  int bus_reads;
  std::vector<std::uint16_t> reads;
  bool iff1;
};

// Halts at kProgram in the given mode with interrupts on, raises INT, and reports the response.
Result interrupt(int mode, std::uint8_t data_bus) {
  Bus bus;
  bus.data_bus = data_bus;
  bus.memory[kProgram] = 0x76;     // HALT
  bus.memory[kProgram + 1] = 0x00; // NOP
  Cpu cpu(Link{&bus});
  bus.cycles = &cpu.TotalExecutedCycles;
  cpu.Reset();
  cpu.DiscardResetSequence();
  cpu.set_reg16(Cpu::PCl, Cpu::PCh, kProgram);
  cpu.set_reg16(Cpu::SPl, Cpu::SPh, kStack);
  cpu.SetInterruptMode(mode);
  cpu.SetIFF1(true);
  cpu.SetIFF2(true);
  for (int cycle = 0; cycle < 40; ++cycle) {
    cpu.ExecuteOne();
  }
  bus.fetches.clear();
  bus.reads.clear();
  cpu.FlagI = true;
  while (bus.acknowledged_at < 0) {
    cpu.ExecuteOne();
  }
  cpu.FlagI = false;
  while (bus.fetches.empty()) {
    cpu.ExecuteOne();
  }
  return {bus.fetches.front().first,
          bus.fetches.front().second - bus.acknowledged_at,
          cpu.reg16(Cpu::SPl, Cpu::SPh),
          cpu.reg16(Cpu::Z, Cpu::W),
          bus.bus_reads,
          bus.reads,
          cpu.IFF1()};
}

} // namespace

TEST_CASE("Z80 IM 0 with an idle bus is IM 1's response", "[z80][z80int]") {
  const auto im0 = interrupt(0, 0xFF);
  const auto im1 = interrupt(1, 0xFF);
  CHECK(im0.next_fetch == 0x0038);
  CHECK(im0.response_cycles == 13);
  CHECK(im0.sp == kStack - 2);
  CHECK(im0.next_fetch == im1.next_fetch);
  CHECK(im0.response_cycles == im1.response_cycles);
  CHECK(im0.sp == im1.sp);
  CHECK(im0.memptr == im1.memptr);
  CHECK(im0.bus_reads == 1);
  CHECK_FALSE(im0.iff1);
}

TEST_CASE("Z80 IM 0 executes a NOP from the bus", "[z80][z80int]") {
  const auto result = interrupt(0, 0x00);
  // Resumes after the HALT with nothing pushed, the acknowledge's 4 T-states plus 2 waits.
  CHECK(result.next_fetch == kProgram + 1);
  CHECK(result.response_cycles == 6);
  CHECK(result.sp == kStack);
  CHECK(result.bus_reads == 1);
  CHECK(result.reads.empty()); // the opcode came from the bus: memory at PC is not read
  CHECK_FALSE(result.iff1);
}

TEST_CASE("Z80 IM 0 executes an RST from the bus", "[z80][z80int]") {
  for (const std::uint8_t opcode : std::initializer_list<std::uint8_t>{0xC7, 0xCF, 0xD7, 0xDF, 0xE7, 0xEF, 0xF7}) {
    const auto result = interrupt(0, opcode);
    // RST p: 11 T-states plus the acknowledge's 2, the unstepped PC pushed, MEMPTR = p.
    CHECK(result.next_fetch == (opcode & 0x38));
    CHECK(result.response_cycles == 13);
    CHECK(result.sp == kStack - 2);
    CHECK(result.memptr == (opcode & 0x38));
    CHECK(result.reads.empty());
  }
}

TEST_CASE("Z80 IM 0 pushes the address after the HALT for an RST from the bus", "[z80][z80int]") {
  Bus bus;
  bus.data_bus = 0xEF; // RST 28
  bus.memory[kProgram] = 0x76;
  Cpu cpu(Link{&bus});
  bus.cycles = &cpu.TotalExecutedCycles;
  cpu.Reset();
  cpu.DiscardResetSequence();
  cpu.set_reg16(Cpu::PCl, Cpu::PCh, kProgram);
  cpu.set_reg16(Cpu::SPl, Cpu::SPh, kStack);
  cpu.SetInterruptMode(0);
  cpu.SetIFF1(true);
  for (int cycle = 0; cycle < 40; ++cycle) {
    cpu.ExecuteOne();
  }
  cpu.FlagI = true;
  for (int cycle = 0; cycle < 20; ++cycle) {
    cpu.ExecuteOne();
  }
  CHECK(bus.memory[kStack - 2] == ((kProgram + 1) & 0xFF));
  CHECK(bus.memory[kStack - 1] == ((kProgram + 1) >> 8));
}
