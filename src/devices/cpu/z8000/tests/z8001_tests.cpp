// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Traps, interrupts, modes and clocks, which the captures of the real chip don't cover.

#include "devices/cpu/z8000/tests/z8001_test_machine.h"
#include "devices/cpu/z8000/z8000_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using vitrine::devices::disassemble_z8000;
using vitrine::devices::Z8000Acknowledge;
using vitrine::test::Z8001TestMachine;

namespace {

constexpr std::uint16_t kSystemSegmented = 0xC000;
constexpr std::uint16_t kSystem = 0x4000;
constexpr std::uint16_t kNormal = 0x0000;

// LDL RR2,#80000800; LDCTL PSAPSEG,R2; LDCTL PSAPOFF,R3; LDL RR14,#80000F00: the status area at 0800, the stack at 0F00.
void set_up(Z8001TestMachine& machine, std::uint16_t fcw, std::initializer_list<std::uint16_t> program) {
  constexpr std::uint16_t kStart = 0x0200;
  machine.run_from(kSystemSegmented, kStart,
                   {0x1402, 0x8000, 0x0800, 0x7D2C, 0x7D3D, 0x140E, 0x8000, 0x0F00, 0x2101, fcw, 0x7D1A});
  machine.put(kStart + 22, program);
  for (int i = 0; i < 6; ++i) {
    machine.cpu.step();
  }
  REQUIRE(machine.cpu.program_counter() == kStart + 22);
  REQUIRE(machine.cpu.fcw() == fcw);
}

std::int64_t clocks(std::uint16_t fcw, std::initializer_list<std::uint16_t> program) {
  Z8001TestMachine machine;
  set_up(machine, fcw, program);
  return machine.step();
}

std::string text(bool segmented, std::initializer_list<std::uint16_t> program) {
  std::map<std::uint32_t, std::uint16_t> memory;
  std::uint32_t address = 0x3'1000;
  for (const auto word : program) {
    memory[address] = word;
    address += 2;
  }
  const auto result = disassemble_z8000(0x3'1000, segmented, [&](std::uint32_t at) { return memory[at]; });
  CHECK(result.length == static_cast<int>(2 * program.size()));
  return result.text;
}

} // namespace

TEST_CASE("Z8001: a system call saves the program counter, the FCW and its own code", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kSystemSegmented, {0x7F12});
  machine.put(0x0818, {0x0000, 0xD800, 0x8100, 0x1234});
  CHECK(machine.step() == 39);
  CHECK(machine.cpu.program_counter() == 0x1'1234);
  CHECK(machine.cpu.fcw() == 0xD800);
  CHECK(machine.cpu.stack_pointer() == 0x0EF8);
  CHECK(machine.word(0x0EF8) == 0x7F12);
  CHECK(machine.word(0x0EFA) == kSystemSegmented);
  CHECK(machine.word(0x0EFC) == 0x8000);
  CHECK(machine.word(0x0EFE) == 0x0218);
}

TEST_CASE("Z8001: a privileged instruction in normal mode traps on the system's stack", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kNormal, {0x7A00});
  machine.put(0x0810, {0x0000, 0xC000, 0x8000, 0x0300});
  machine.put(0x0300, {0x7B00}); // IRET
  machine.cpu.set_word_register(15, 0x0700);
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x0300);
  CHECK(machine.cpu.stack_pointer() == 0x0EF8);
  CHECK(machine.word(0x0EF8) == 0x7A00);
  CHECK(machine.word(0x0EFA) == kNormal);
  machine.cpu.step();
  CHECK(machine.cpu.fcw() == kNormal);
  CHECK(machine.cpu.word_register(15) == 0x0700);
  CHECK(machine.cpu.other_stack_offset() == 0x0F00);
  CHECK(machine.cpu.program_counter() == 0x0218);
}

TEST_CASE("Z8001: an extended instruction traps, there being no unit for it", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kSystemSegmented, {0x8E01});
  machine.put(0x0808, {0x0000, 0xC000, 0x8000, 0x0300});
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x0300);
  CHECK(machine.word(0x0EF8) == 0x8E01);
}

TEST_CASE("Z8001: a vectored interrupt waits for its enable and takes a program counter from the table", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kSystemSegmented, {0x8D07, 0x7C05, 0x8D07}); // NOP; EI VI; NOP
  machine.put(0x0838, {0x0000, 0xC000});
  machine.put(0x083C + 2 * 0x08, {0x8100, 0x4000});
  machine.identifier = 0x0008;
  machine.cpu.set_vectored(true);
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x0218);
  machine.cpu.step();
  CHECK(machine.cpu.fcw() == 0xD000);
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x1'4000);
  CHECK(machine.cpu.fcw() == kSystemSegmented);
  CHECK(machine.word(0x0EF8) == 0x0008);
  CHECK(machine.word(0x0EFA) == 0xD000);
  CHECK(machine.word(0x0EFE) == 0x021A);
  REQUIRE(machine.acknowledged.size() == 1);
  CHECK(machine.acknowledged[0] == Z8000Acknowledge::Vectored);
}

TEST_CASE("Z8001: an NMI is an edge and ends HALT", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kSystemSegmented, {0x7A00});
  machine.put(0x0828, {0x0000, 0xC000, 0x8000, 0x0300});
  machine.cpu.step();
  REQUIRE(machine.cpu.halted());
  CHECK(machine.step() == 3);
  machine.cpu.set_nmi(true);
  machine.cpu.step();
  CHECK_FALSE(machine.cpu.halted());
  CHECK(machine.cpu.program_counter() == 0x0300);
  machine.put(0x0300, {0x8D07});
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x0302);
  CHECK(machine.acknowledged.size() == 1);
}

TEST_CASE("Z8001: a segment trap comes before a vectored interrupt", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, 0xD800, {0x8D07});
  machine.put(0x0820, {0x0000, 0xC000, 0x8000, 0x0300});
  machine.cpu.set_vectored(true);
  machine.cpu.set_non_vectored(true);
  machine.cpu.set_segment_trap(true);
  machine.cpu.step();
  CHECK(machine.cpu.program_counter() == 0x0300);
  CHECK(machine.acknowledged.at(0) == Z8000Acknowledge::SegmentTrap);
}

TEST_CASE("Z8001: an interrupt comes between the turns of a block move, which then goes on", "[z8000]") {
  Z8001TestMachine machine;
  // LDIRB @RR4,@RR6,R8
  set_up(machine, kSystemSegmented, {0xBA61, 0x0840});
  machine.put(0x0828, {0x0000, 0xC000, 0x8000, 0x0300});
  machine.put(0x0300, {0x7B00});
  machine.put(0x0400, {0x1122, 0x3344});
  machine.cpu.set_long_register(4, 0x8000'0500);
  machine.cpu.set_long_register(6, 0x8000'0400);
  machine.cpu.set_word_register(8, 4);
  CHECK(machine.step() == 20);
  CHECK(machine.step() == 9);
  machine.cpu.set_nmi(true);
  machine.cpu.step();
  CHECK(machine.word(0x0EFE) == 0x0216); // back to the instruction itself
  machine.cpu.step();
  CHECK(machine.step() == 20); // which starts afresh
  CHECK(machine.step() == 9);
  CHECK(machine.cpu.program_counter() == 0x021A);
  CHECK(machine.word(0x0500) == 0x1122);
  CHECK(machine.word(0x0502) == 0x3344);
}

TEST_CASE("Z8001: addresses take their clocks by the manual's tables", "[z8000]") {
  // ADD R0,...
  CHECK(clocks(kSystem, {0x8110}) == 4);
  CHECK(clocks(kSystem, {0x0100, 0x0001}) == 7);
  CHECK(clocks(kSystem, {0x4100, 0x0400}) == 9);
  CHECK(clocks(kSystemSegmented, {0x4100, 0x0040}) == 10);
  CHECK(clocks(kSystemSegmented, {0x4100, 0x8000, 0x0400}) == 12);
  CHECK(clocks(kSystem, {0x4110, 0x0400}) == 10);
  CHECK(clocks(kSystemSegmented, {0x4110, 0x0040}) == 10);
  CHECK(clocks(kSystemSegmented, {0x4110, 0x8000, 0x0400}) == 13);
  // CALL and LDPS of an address, PUSH from one
  CHECK(clocks(kSystem, {0x5F00, 0x0400}) == 12);
  CHECK(clocks(kSystemSegmented, {0x5F00, 0x0040}) == 18);
  CHECK(clocks(kSystemSegmented, {0x5F00, 0x8000, 0x0400}) == 20);
  CHECK(clocks(kSystemSegmented, {0x7900, 0x0040}) == 20);
  CHECK(clocks(kSystemSegmented, {0x7900, 0x8000, 0x0400}) == 22);
  CHECK(clocks(kSystemSegmented, {0x53E0, 0x0040}) == 14);
  CHECK(clocks(kSystemSegmented, {0x53E0, 0x8000, 0x0400}) == 16);
  // LDM of four registers, SLL by five, MULT by nought
  CHECK(clocks(kSystem, {0x1C41, 0x0803}) == 11 + 4 * 3);
  CHECK(clocks(kSystem, {0xB301, 0x0005}) == 13 + 5 * 3);
  CHECK(clocks(kSystem, {0x1900, 0x0000}) == 18);
  CHECK(clocks(kSystem, {0x1900, 0x0003}) == 70);
}

TEST_CASE("Z8001: a state holds everything", "[z8000]") {
  Z8001TestMachine machine;
  set_up(machine, kSystemSegmented, {0xA900, 0xE8FE}); // INC R0,#1; JR back
  for (int i = 0; i < 5; ++i) {
    machine.cpu.step();
  }
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  machine.cpu.sync_state(writer);
  for (int i = 0; i < 7; ++i) {
    machine.cpu.step();
  }
  Z8001TestMachine other;
  other.memory = machine.memory;
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.cpu.sync_state(reader);
  for (int i = 0; i < 7; ++i) {
    other.cpu.step();
  }
  CHECK(other.cpu.word_register(0) == machine.cpu.word_register(0));
  CHECK(other.cpu.program_counter() == machine.cpu.program_counter());
  CHECK(other.cpu.cycles() == machine.cpu.cycles());
}

TEST_CASE("Z8000 disassembler: Zilog's notation in both modes", "[z8000]") {
  CHECK(text(true, {0x2101, 0x1234}) == "LD R1,#%1234");
  CHECK(text(true, {0x6101, 0x8300, 0x4000}) == "LD R1,<<3>>%4000");
  CHECK(text(true, {0x6121, 0x0340}) == "LD R1,|<<3>>%40|(R2)");
  CHECK(text(false, {0x6121, 0x0340}) == "LD R1,%0340(R2)");
  CHECK(text(true, {0x2041}) == "LDB RH1,@RR4");
  CHECK(text(false, {0x2041}) == "LDB RH1,@R4");
  CHECK(text(true, {0x1402, 0x8000, 0x0800}) == "LDL RR2,#%80000800");
  CHECK(text(true, {0x7D2C}) == "LDCTL PSAPSEG,R2");
  CHECK(text(true, {0xBA61, 0x0840}) == "LDIRB @RR4,@RR6,R8");
  CHECK(text(true, {0x3A06, 0x0104}) == "OUTB %0104,RH0");
  CHECK(text(true, {0xE6FE}) == "JR Z,%0FFE");
  CHECK(text(true, {0xDFFF}) == "CALR %1004");
  CHECK(text(true, {0x7B00}) == "IRET");
  CHECK(text(true, {0x9E08}) == "RET");
  CHECK(text(true, {0x7C05}) == "EI VI");
  CHECK(text(true, {0x1C41, 0x0803}) == "LDM R8,@RR4,#4");
  CHECK(text(true, {0xB301, 0xFFFB}) == "SRL R0,#5");
  CHECK(text(true, {0x4D05, 0x8000, 0x0400, 0x55AA}) == "LD <<0>>%0400,#%55AA");
  CHECK(text(true, {0x7800}) == "DW %7800");
}
