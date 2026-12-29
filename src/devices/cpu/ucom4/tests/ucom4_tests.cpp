// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// NEC's four-bit processors of the uCOM-4 family.

#include "devices/cpu/ucom4/ucom4.h"
#include "devices/cpu/ucom4/ucom4_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <vector>

namespace {

using namespace vitrine::devices;
using Model = Ucom4Model;

struct Pins {
  std::array<std::uint8_t, 4> outside{};
  std::array<std::uint8_t, 9> ports{};
  int ticks = 0;

  void instruction_start(std::uint16_t /*address*/) {}
  [[nodiscard]] std::uint8_t read_port(int port) const { return outside[static_cast<std::size_t>(port)]; }
  void write_port(int port, std::uint8_t lines) { ports[static_cast<std::size_t>(port)] = lines; }
  void tick() { ++ticks; }
};
using Cpu = Ucom4<Pins>;

struct Part {
  std::size_t address;
  std::vector<std::uint8_t> code;
};

[[nodiscard]] Cpu chip(Pins& pins, std::initializer_list<Part> parts, Model model = Model::D553) {
  std::vector<std::uint8_t> rom(Cpu::rom_size(model));
  for (const Part& part : parts) {
    std::ranges::copy(part.code, rom.begin() + static_cast<std::ptrdiff_t>(part.address));
  }
  Cpu cpu(pins, model, rom);
  cpu.power_on();
  return cpu;
}

void steps(Cpu& cpu, int count) {
  for (int step = 0; step < count; ++step) {
    cpu.step();
  }
}

} // namespace

TEST_CASE("uCOM-4: a program has the size that its chip has", "[ucom4]") {
  Pins pins;
  CHECK_THROWS_AS(Cpu(pins, Model::D552, std::vector<std::uint8_t>(0x800)), std::runtime_error);
}

TEST_CASE("uCOM-4: of a row of LI only the first counts", "[ucom4]") {
  Pins pins;
  Cpu cpu = chip(pins, {{0, {0x95, 0x96, 0x97, 0x00, 0x98}}});
  steps(cpu, 3);
  CHECK(cpu.accumulator() == 5);
  steps(cpu, 2);
  CHECK(cpu.accumulator() == 8);
}

TEST_CASE("uCOM-4: a skipped instruction takes its time, with its operand", "[ucom4]") {
  Pins pins;
  // STC; TC skips LDI $12; then LI 3
  Cpu cpu = chip(pins, {{0, {0x1B, 0x04, 0x15, 0x12, 0x93}}});
  steps(cpu, 3);
  CHECK(cpu.data_pointer() == 0);
  CHECK(pins.ticks == 4);
  steps(cpu, 1);
  CHECK(cpu.accumulator() == 3);
}

TEST_CASE("uCOM-4: memory with its pointer's exchange and count", "[ucom4]") {
  Pins pins;
  // LDI $0F; LI 7; XMI 1: into $0F, the pointer to $10, and it skips
  Cpu cpu = chip(pins, {{0, {0x15, 0x0F, 0x97, 0x3D, 0x91, 0x92}}});
  steps(cpu, 3);
  CHECK(cpu.ram()[0x0F] == 7);
  CHECK(cpu.data_pointer() == 0x10);
  CHECK(cpu.accumulator() == 0);
  steps(cpu, 2);
  CHECK(cpu.accumulator() == 2);
}

TEST_CASE("uCOM-4: sums", "[ucom4]") {
  Pins pins;
  // M = 9; 7 + 9 + 1 = 17; DAA makes a 7 of the 1
  Cpu cpu = chip(pins, {{0, {0x99, 0x02, 0x1B, 0x97, 0x19, 0x06}}});
  steps(cpu, 5);
  CHECK(cpu.accumulator() == 1);
  CHECK(cpu.carry());
  steps(cpu, 1);
  CHECK(cpu.accumulator() == 7);
}

TEST_CASE("uCOM-4: ports", "[ucom4]") {
  Pins pins;
  pins.outside = {0x5, 0x9, 0x2, 0x0};
  // OCD $A4: D and C; LDZ 2; IP: what is outside as well; LDZ 6; SPB 3; LDZ 8; LI 15; OP; IA
  Cpu cpu = chip(pins, {{0, {0x1E, 0xA4, 0x82, 0x32, 0x86, 0x73, 0x88, 0x9F, 0x0E, 0x40}}});
  steps(cpu, 3);
  CHECK(pins.ports[2] == 0x4);
  CHECK(pins.ports[3] == 0xA);
  CHECK(cpu.accumulator() == 0x6);
  steps(cpu, 5);
  CHECK(pins.ports[6] == 0x8);
  CHECK(pins.ports[8] == 0x7); // I has three pins
  steps(cpu, 1);
  CHECK(cpu.accumulator() == 0x5);
}

TEST_CASE("uCOM-4: a call and a return that skips", "[ucom4]") {
  Pins pins;
  // CZP $10; LI 1 (skipped); NOP; LI 2
  Cpu cpu = chip(pins, {{0, {0xB4, 0x91, 0x00, 0x92}}, {0x10, {0x49}}});
  steps(cpu, 5);
  CHECK(cpu.accumulator() == 2);
}

TEST_CASE("uCOM-4: the pin INT and the timer", "[ucom4]") {
  Pins pins;
  // EI; NOP; NOP. At $3C: LI 6; RT
  Cpu cpu = chip(pins, {{0, {0x31, 0x00, 0x00, 0x00}}, {0x3C, {0x96, 0x48}}});
  steps(cpu, 2);
  cpu.set_interrupt(true);
  steps(cpu, 1);
  CHECK(cpu.accumulator() == 6);
  steps(cpu, 1);
  CHECK(cpu.next_address() == 2);

  // STM 0; TTM; JMP $002: over after 63 cycles, and then on to LI 4
  Pins others;
  Cpu timed = chip(others, {{0, {0x14, 0x00, 0x05, 0xA0, 0x02, 0x94}}});
  while (timed.accumulator() != 4 && others.ticks < 200) {
    timed.step();
  }
  CHECK(others.ticks > 63);
  CHECK(others.ticks < 72);
}

TEST_CASE("uCOM-4: the uCOM-44 has less", "[ucom4]") {
  Pins pins;
  // LDI $41; LI 3; S: the file above 3 is 0 again; INM isn't there
  Cpu cpu = chip(pins, {{0, {0x15, 0x41, 0x93, 0x02, 0x1D}}}, Model::D552);
  steps(cpu, 4);
  CHECK(cpu.ram().size() == 0x40);
  CHECK(cpu.ram()[0x01] == 3);
}

TEST_CASE("uCOM-4: the disassembler has NEC's mnemonics", "[ucom4]") {
  CHECK(disassemble_ucom4(0, 0x90, 0).text == "CLA");
  CHECK(disassemble_ucom4(0, 0x95, 0).text == "LI $5");
  CHECK(disassemble_ucom4(0, 0x15, 0x3F).text == "LDI $3F");
  CHECK(disassemble_ucom4(0, 0x15, 0x3F).length == 2);
  CHECK(disassemble_ucom4(0, 0xA3, 0x21).text == "JMP $321");
  CHECK(disassemble_ucom4(0x13F, 0xC5, 0).text == "JCP $145");
  CHECK(disassemble_ucom4(0, 0x28, 0).text == "X");
  CHECK(disassemble_ucom4(0, 0x2A, 0).text == "XM 2");
  CHECK(disassemble_ucom4(0, 0x45, 0).text == "?");
}
