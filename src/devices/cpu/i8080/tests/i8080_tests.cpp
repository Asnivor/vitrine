// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2018 Nicolas Allemand
// Derived from: github.com/superzazu/8080 @ 274ffd700b (i8080_tests.c: the four exercisers' CP/M BDOS stub and runner)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The Intel 8080 against superzazu's four exercisers (TST8080, CPUTEST, 8080PRE and 8080EXM), run as
// its i8080_tests.c does: a CP/M BDOS stub at &0005, output collected, the pass message and the total
// T-state count checked. The exercisers are local files (tests/data/local/radio86rk/cpu_tests/); a
// missing one skips its test. 8080EXM executes some 2.9 billion instructions, so it is hidden as
// [.slow]: run it by name or with "[.slow]".

#include "devices/cpu/i8080/i8080.h"
#include "devices/cpu/i8080/i8080_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

using vitrine::devices::I8080;
using vitrine::devices::I8080Disassembly;
using vitrine::devices::disassemble_i8080;

struct Link;

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::string output;
  bool finished = false;
  I8080<Link>* cpu = nullptr;
};

struct Link {
  Bus* bus = nullptr;
  std::uint8_t fetch(std::uint16_t address) { return bus->memory[address]; }
  std::uint8_t read(std::uint16_t address) { return bus->memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { bus->memory[address] = value; }
  std::uint8_t input(std::uint8_t) { return 0; }
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t, bool) {}
};

using Cpu = I8080<Link>;

// The CP/M BDOS calls superzazu's test runner serves: C = 2 prints E, C = 9 prints the string at DE
// up to '$'. Port 0 ends the test, port 1 is the BDOS entry at &0005.
void Link::output(std::uint8_t port, std::uint8_t) {
  if (port == 0) {
    bus->finished = true;
    return;
  }
  if (port != 1 || bus->cpu == nullptr) {
    return;
  }
  const std::uint8_t operation = bus->cpu->C;
  if (operation == 2) {
    bus->output += static_cast<char>(bus->cpu->E);
  } else if (operation == 9) {
    std::uint16_t address = static_cast<std::uint16_t>((bus->cpu->D << 8) | bus->cpu->E);
    while (bus->memory[address] != '$') {
      bus->output += static_cast<char>(bus->memory[address++]);
    }
  }
}

std::optional<std::vector<std::uint8_t>> read_exerciser(const std::string& name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/radio86rk/cpu_tests" / name;
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

struct Result {
  std::string output;
  std::uint64_t cycles = 0;
};

Result run_exerciser(const std::string& name) {
  const auto image = read_exerciser(name);
  if (!image) {
    SKIP("Missing local 8080 exerciser " + name + " in tests/data/local/radio86rk/cpu_tests");
  }
  REQUIRE(image->size() <= 0x10000 - 0x100);
  Bus bus;
  Link link{&bus};
  Cpu cpu(link);
  bus.cpu = &cpu;
  std::copy(image->begin(), image->end(), bus.memory.begin() + 0x100);
  // The test runner's stubs: OUT 0,A stops the test at &0000; OUT 1,A is the BDOS call at &0005.
  bus.memory[0x0000] = 0xD3;
  bus.memory[0x0001] = 0x00;
  bus.memory[0x0005] = 0xD3;
  bus.memory[0x0006] = 0x01;
  bus.memory[0x0007] = 0xC9;
  cpu.PC = 0x100;
  while (!bus.finished) {
    cpu.step();
  }
  return {bus.output, cpu.cycles};
}

I8080Disassembly disassemble(const std::vector<std::uint8_t>& code, std::uint16_t address = 0) {
  return disassemble_i8080(address, [&](std::uint16_t at) { return code[at]; });
}

} // namespace

TEST_CASE("8080 exerciser: TST8080 passes in 4924 cycles (local)", "[i8080][local]") {
  const Result result = run_exerciser("TST8080.COM");
  INFO(result.output);
  CHECK(result.output.find("CPU IS OPERATIONAL") != std::string::npos);
  CHECK(result.cycles == 4924);
}

TEST_CASE("8080 exerciser: CPUTEST passes (local)", "[i8080][local]") {
  const Result result = run_exerciser("CPUTEST.COM");
  INFO(result.output);
  CHECK(result.output.find("CPU TESTS OK") != std::string::npos);
  CHECK(result.cycles == 255653383);
}

TEST_CASE("8080 exerciser: 8080PRE passes (local)", "[i8080][local]") {
  const Result result = run_exerciser("8080PRE.COM");
  INFO(result.output);
  CHECK(result.output.find("8080 Preliminary tests complete") != std::string::npos);
  CHECK(result.cycles == 7817);
}

TEST_CASE("8080 exerciser: 8080EXM passes (local)", "[i8080][local][.slow]") {
  const Result result = run_exerciser("8080EXM.COM");
  INFO(result.output);
  CHECK(result.output.find("Tests complete") != std::string::npos);
  CHECK(result.output.find("FAIL") == std::string::npos);
  CHECK(result.cycles == 23803381171ULL);
}

TEST_CASE("8080: cycle counts, flags, PSW and interrupts", "[i8080]") {
  Bus bus;
  Link link{&bus};
  Cpu cpu(link);
  bus.cpu = &cpu;
  // MVI A,7Fh; ADI 01h; DAA; MOV B,A; PUSH PSW; POP D; EI; NOP; NOP at &0100
  const std::uint8_t code[] = {0x3E, 0x7F, 0xC6, 0x01, 0x27, 0x47, 0xF5, 0xD1, 0xFB, 0x00, 0x00};
  std::copy(std::begin(code), std::end(code), bus.memory.begin() + 0x100);
  cpu.PC = 0x100;
  cpu.SP = 0xFF00;

  CHECK(cpu.step() == 7);  // MVI A,7Fh
  CHECK(cpu.A == 0x7F);
  CHECK(cpu.step() == 7);  // ADI 01h
  CHECK(cpu.A == 0x80);
  CHECK(cpu.SF);
  CHECK(cpu.HF);
  CHECK_FALSE(cpu.CF);
  CHECK_FALSE(cpu.PF);     // one bit set: odd parity
  CHECK(cpu.step() == 4);  // DAA: 7Fh + 1 half-carried, so it adds 06h: A = 86h
  CHECK(cpu.A == 0x86);
  CHECK_FALSE(cpu.HF);
  CHECK(cpu.step() == 5);  // MOV B,A
  CHECK(cpu.B == 0x86);
  CHECK(cpu.step() == 11); // PUSH PSW
  CHECK(cpu.SP == 0xFEFE);
  CHECK(bus.memory[0xFEFE] == 0x82); // SF set, bit 1 always set
  CHECK(bus.memory[0xFEFF] == 0x86);
  CHECK(cpu.step() == 10); // POP D
  CHECK(cpu.SP == 0xFF00);
  CHECK(cpu.D == 0x86);
  CHECK(cpu.E == 0x82);
  CHECK_FALSE(cpu.inte());
  CHECK(cpu.step() == 4);  // EI
  CHECK(cpu.inte());
  cpu.set_interrupt(true, 0xCF); // RST 1 -> &0008
  CHECK(cpu.interrupt_pending());
  CHECK(cpu.step() == 4);  // the NOP after EI: the interrupt is still held off
  CHECK(cpu.PC == 0x10A);
  CHECK(cpu.interrupt_pending());
  CHECK(cpu.step() == 11); // RST 1
  CHECK(cpu.PC == 0x0008);
  CHECK(cpu.SP == 0xFEFE);
  CHECK(bus.memory[0xFEFE] == 0x0A); // return address 010Ah
  CHECK(bus.memory[0xFEFF] == 0x01);
  CHECK_FALSE(cpu.inte());
}

TEST_CASE("8080: HLT wakes on an interrupt and HOLD asserts HLDA", "[i8080]") {
  Bus bus;
  Link link{&bus};
  Cpu cpu(link);
  bus.cpu = &cpu;
  bus.memory[0x100] = 0xFB; // EI
  bus.memory[0x101] = 0x76; // HLT
  cpu.PC = 0x100;
  cpu.SP = 0xFF00;
  CHECK(cpu.step() == 4);
  CHECK(cpu.step() == 7);
  CHECK(cpu.Halted);
  const std::uint64_t before = cpu.cycles;
  CHECK(cpu.step() == 4); // one idle step while halted
  CHECK(cpu.cycles == before + 4);
  cpu.set_interrupt(true, 0xFF); // RST 7 -> &0038
  CHECK(cpu.step() == 11);
  CHECK(cpu.PC == 0x0038);
  CHECK_FALSE(cpu.Halted);
  CHECK_FALSE(cpu.interrupt_pending());

  cpu.set_hold(true);
  CHECK(cpu.hlda());
  const std::uint64_t held = cpu.cycles;
  CHECK(cpu.step() == 0);
  CHECK(cpu.cycles == held);
  cpu.set_hold(false);
  CHECK_FALSE(cpu.hlda());
}

namespace {

// A bus with an interrupt controller on it, which answers the pulses with these bytes.
struct ControllerLink {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 3> answers{};
  std::size_t pulses = 0;
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t input(std::uint8_t) { return 0; }
  void output(std::uint8_t, std::uint8_t) {}
  void instruction_start(std::uint16_t, bool) {}
  std::uint8_t interrupt_acknowledge() { return answers[pulses++]; }
};

} // namespace

TEST_CASE("8080: an interrupt controller's CALL takes its address from the acknowledge", "[i8080]") {
  ControllerLink link;
  I8080<ControllerLink> cpu(link);
  link.answers = {0xCD, 0xE4, 0xF7}; // CALL F7E4h, as an 8259 gives it
  link.memory[0x100] = 0xFB;         // EI
  link.memory[0x101] = 0x76;         // HLT
  cpu.PC = 0x100;
  cpu.SP = 0xFF00;
  cpu.step();
  cpu.step();
  cpu.set_interrupt(true);
  const std::uint64_t before = cpu.cycles;
  CHECK(cpu.step() == 17);
  CHECK(cpu.cycles == before + 17);
  CHECK(link.pulses == 3);
  CHECK(cpu.PC == 0xF7E4);
  CHECK(cpu.SP == 0xFEFE);
  CHECK(link.memory[0xFEFE] == 0x02);
  CHECK(link.memory[0xFEFF] == 0x01);
  CHECK_FALSE(cpu.IFF);
  CHECK_FALSE(cpu.Halted);

  // An RST needs one pulse.
  link.answers = {0xCF, 0, 0};
  link.pulses = 0;
  cpu.IFF = true;
  cpu.set_interrupt(true);
  CHECK(cpu.step() == 11);
  CHECK(link.pulses == 1);
  CHECK(cpu.PC == 0x0008);
}

TEST_CASE("8080: disassembler decodes Intel syntax and the undocumented aliases", "[i8080]") {
  const std::vector<std::uint8_t> code = {
      0x00,             // NOP
      0x01, 0x34, 0x12, // LXI B, 1234h
      0x7E,             // MOV A, M
      0x3E, 0x56,       // MVI A, 56h
      0xC3, 0x00, 0x01, // JMP 0100h
      0xD3, 0x12,       // OUT 12h
      0xDB, 0x34,       // IN 34h
      0xCD, 0x78, 0x56, // CALL 5678h
      0xF5,             // PUSH PSW
      0xC1,             // POP B
      0xE9,             // PCHL
      0xCB, 0x00, 0x01, // JMP 0100h (undocumented alias)
      0xFF,             // RST 7
  };
  const std::vector<std::pair<std::uint16_t, I8080Disassembly>> expected = {
      {0, {"NOP", 1}},
      {1, {"LXI B, 1234h", 3}},
      {4, {"MOV A, M", 1}},
      {5, {"MVI A, 56h", 2}},
      {7, {"JMP 0100h", 3}},
      {10, {"OUT 12h", 2}},
      {12, {"IN 34h", 2}},
      {14, {"CALL 5678h", 3}},
      {17, {"PUSH PSW", 1}},
      {18, {"POP B", 1}},
      {19, {"PCHL", 1}},
      {20, {"JMP 0100h", 3}},
      {23, {"RST 7", 1}},
  };
  for (const auto& [address, want] : expected) {
    const I8080Disassembly got = disassemble(code, address);
    INFO(address);
    CHECK(got.text == want.text);
    CHECK(got.length == want.length);
  }
}

TEST_CASE("8080: state round-trips", "[i8080]") {
  Bus bus;
  Link link{&bus};
  Cpu cpu(link);
  bus.cpu = &cpu;
  const std::uint8_t code[] = {0x3E, 0x7F, 0xC6, 0x01, 0x47, 0xFB};
  std::copy(std::begin(code), std::end(code), bus.memory.begin() + 0x100);
  cpu.PC = 0x100;
  cpu.SP = 0xFF00;
  cpu.step();
  cpu.step();
  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    cpu.sync_state(writer);
  }
  Bus other_bus;
  Link other_link{&other_bus};
  Cpu copy(other_link);
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    copy.sync_state(reader);
    reader.finish();
  }
  CHECK(copy.A == cpu.A);
  CHECK(copy.PC == cpu.PC);
  CHECK(copy.SP == cpu.SP);
  CHECK(copy.SF == cpu.SF);
  CHECK(copy.ZF == cpu.ZF);
  CHECK(copy.HF == cpu.HF);
  CHECK(copy.PF == cpu.PF);
  CHECK(copy.CF == cpu.CF);
  CHECK(copy.cycles == cpu.cycles);
}

namespace {

// A bus that keeps the stack in a memory of its own, as the Vector-06C's RAM disk does.
struct StackLink {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 0x10000> stack{};
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t read_stack(std::uint16_t address) { return stack[address]; }
  void write_stack(std::uint16_t address, std::uint8_t value) { stack[address] = value; }
  std::uint8_t input(std::uint8_t) { return 0; }
  void output(std::uint8_t, std::uint8_t) {}
  void instruction_start(std::uint16_t, bool) {}
};

} // namespace

TEST_CASE("8080: a bus can tell the stack's accesses from the others", "[i8080]") {
  StackLink link;
  I8080<StackLink> cpu(link);
  // LXI SP,8000h; LXI H,1234h; PUSH H; POP D; CALL 0020h; ... 0020h: XTHL; MOV M,L; RET
  const std::uint8_t code[] = {0x31, 0x00, 0x80, 0x21, 0x34, 0x12, 0xE5, 0xD1, 0xCD, 0x20, 0x00};
  std::copy(std::begin(code), std::end(code), link.memory.begin());
  link.memory[0x20] = 0xE3;
  link.memory[0x21] = 0x75;
  link.memory[0x22] = 0xC9;
  for (int instruction = 0; instruction < 6; ++instruction) {
    cpu.step();
  }
  CHECK(cpu.de() == 0x1234);
  CHECK(cpu.hl() == 0x000B); // the return address, from the stack
  CHECK(link.stack[0x7FFE] == 0x34);
  CHECK(link.stack[0x7FFF] == 0x12);
  CHECK(link.memory[0x7FFE] == 0);
  cpu.step();
  CHECK(link.memory[0x000B] == 0x0B); // MOV M is no stack access
  cpu.step();
  CHECK(cpu.PC == 0x1234);
}
