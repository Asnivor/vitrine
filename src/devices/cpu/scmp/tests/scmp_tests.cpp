// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SC/MP's instructions, addressing, times and interrupt against National's manuals, and its disassembler.

#include "devices/cpu/scmp/scmp.h"
#include "devices/cpu/scmp/scmp_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::disassemble_scmp;
using vitrine::devices::Scmp;

struct Bus {
  std::array<std::uint8_t, 65536> memory{};
  bool a = false;
  bool b = false;
  bool in = false;
  std::vector<bool> out;
  std::uint8_t flags = 0xFF;
  int halts = 0;
  int interrupts = 0;

  void instruction_start(std::uint16_t /*pc*/, bool interrupt) { interrupts += interrupt ? 1 : 0; }
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  [[nodiscard]] bool sense_a() const { return a; }
  [[nodiscard]] bool sense_b() const { return b; }
  void flags_changed(std::uint8_t value) { flags = value; }
  [[nodiscard]] bool serial_in() const { return in; }
  void serial_out(bool level) { out.push_back(level); }
  void halt_pulse() { ++halts; }
};

struct Machine {
  Bus bus;
  Scmp<Bus> cpu{bus};

  Machine() { cpu.reset(); }
  // Puts code after a reset, at address 1, and runs it.
  int run(std::initializer_list<std::uint8_t> code, int instructions = 1) {
    std::copy(code.begin(), code.end(), bus.memory.begin() + 1);
    cpu.set_next_pc(1);
    int cycles = 0;
    for (int count = 0; count < instructions; ++count) {
      cycles += cpu.step();
    }
    return cycles;
  }
};

} // namespace

TEST_CASE("SC/MP: a reset starts at address 1", "[scmp]") {
  Machine machine;
  CHECK(machine.cpu.next_pc() == 1);
  CHECK(machine.bus.flags == 0);
}

TEST_CASE("SC/MP: immediate and extension arithmetic", "[scmp]") {
  Machine machine;
  CHECK(machine.run({0xC4, 0x5A}) == 10);
  CHECK(machine.cpu.AC == 0x5A);
  CHECK(machine.run({0x01, 0xC4, 0x25, 0x70}, 3) == 7 + 10 + 7); // XAE, LDI, ADE
  CHECK(machine.cpu.AC == 0x7F);
  CHECK(machine.run({0x03, 0xF4, 0x00}, 2) == 5 + 11); // SCL, ADI
  CHECK(machine.cpu.AC == 0x80);
  CHECK((machine.cpu.SR & 0xC0) == 0x40);              // an overflow and no carry
  CHECK(machine.run({0x03, 0xFC, 0x01}, 2) == 5 + 12); // CAI
  CHECK(machine.cpu.AC == 0x7F);
  CHECK((machine.cpu.SR & 0xC0) == 0xC0);
}

TEST_CASE("SC/MP: decimal addition carries between its digits", "[scmp]") {
  const auto sum = [](std::uint8_t left, std::uint8_t right, bool carry) {
    Machine machine;
    CHECK(machine.run({0xC4, left, static_cast<std::uint8_t>(carry ? 0x03 : 0x02), 0xEC, right}, 3) == 10 + 5 + 15);
    return machine.cpu.AC | ((machine.cpu.SR & 0x80) << 1);
  };
  CHECK(sum(0x09, 0x08, false) == 0x17);
  CHECK(sum(0x15, 0x27, true) == 0x43);
  CHECK(sum(0x99, 0x99, true) == 0x199);
  CHECK(sum(0x50, 0x50, false) == 0x100);
}

TEST_CASE("SC/MP: a memory reference is relative to a pointer, the counter or E", "[scmp]") {
  Machine machine;
  machine.bus.memory[0x0F10] = 0x11;
  machine.bus.memory[0x0F0F] = 0x22;
  machine.bus.memory[0x0012] = 0x33;
  machine.cpu.P[1] = 0x0F10;
  CHECK(machine.run({0xC1, 0x00}) == 18);
  CHECK(machine.cpu.AC == 0x11);
  machine.run({0xC1, 0xFF});
  CHECK(machine.cpu.AC == 0x22);
  machine.run({0xC0, 0x10}); // from the operand's own address, 2
  CHECK(machine.cpu.AC == 0x33);
  machine.cpu.E = 0xFF;
  machine.run({0xC1, 0x80});
  CHECK(machine.cpu.AC == 0x22);

  machine.run({0xC5, 0x01}); // after
  CHECK(machine.cpu.AC == 0x11);
  CHECK(machine.cpu.P[1] == 0x0F11);
  machine.run({0xCD, 0xFE}); // before
  CHECK(machine.bus.memory[0x0F0F] == 0x11);
  CHECK(machine.cpu.P[1] == 0x0F0F);

  machine.cpu.P[2] = 0x1FFF; // the sum stays in its page
  machine.run({0xCA, 0x01});
  CHECK(machine.bus.memory[0x1000] == 0x11);

  CHECK(machine.run({0xA9, 0x00}) == 22);
  CHECK(machine.cpu.AC == 0x12);
  CHECK(machine.bus.memory[0x0F0F] == 0x12);
  machine.run({0xB9, 0x00});
  CHECK(machine.bus.memory[0x0F0F] == 0x11);
}

TEST_CASE("SC/MP: jumps and their times", "[scmp]") {
  Machine machine;
  CHECK(machine.run({0x90, 0x10}) == 11);
  CHECK(machine.cpu.next_pc() == 0x13);
  machine.cpu.AC = 0;
  CHECK(machine.run({0x9C, 0x10}) == 9);
  CHECK(machine.cpu.next_pc() == 3);
  CHECK(machine.run({0x98, 0xFE}) == 11);
  CHECK(machine.cpu.next_pc() == 1);
  machine.cpu.AC = 0x80;
  CHECK(machine.run({0x94, 0x10}) == 9);
  machine.cpu.P[3] = 0x0F20;
  CHECK(machine.run({0x3F}) == 7);
  CHECK(machine.cpu.next_pc() == 0x0F21);
  CHECK(machine.cpu.P[3] == 1);
}

TEST_CASE("SC/MP: shifts, the pointers, the delay and serial", "[scmp]") {
  Machine machine;
  machine.cpu.AC = 0x81;
  machine.run({0x1E});
  CHECK(machine.cpu.AC == 0xC0);
  machine.run({0x03, 0x1F}, 2);
  CHECK(machine.cpu.AC == 0xE0);
  CHECK((machine.cpu.SR & 0x80) == 0);
  machine.run({0x1C});
  CHECK(machine.cpu.AC == 0x70);
  machine.run({0x37, 0xC4, 0x12, 0x33}, 3);
  CHECK(machine.cpu.P[3] == 0x7012);

  machine.cpu.AC = 5;
  CHECK(machine.run({0x8F, 0x03}) == 13 + 10 + 6 + 1536);
  CHECK(machine.cpu.AC == 0xFF);

  machine.cpu.E = 0x01;
  machine.bus.in = true;
  machine.run({0x19});
  CHECK(machine.cpu.E == 0x80);
  CHECK(machine.bus.out == std::vector<bool>{true});
  machine.run({0x00});
  CHECK(machine.bus.halts == 1);
}

TEST_CASE("SC/MP: the status register's flags, senses and interrupt", "[scmp]") {
  Machine machine;
  machine.cpu.AC = 0x37;
  machine.run({0x07});
  CHECK(machine.bus.flags == 0x07);
  CHECK((machine.cpu.SR & 0x30) == 0);
  machine.bus.b = true;
  machine.run({0x06});
  CHECK(machine.cpu.AC == 0x27);

  machine.cpu.P[3] = 0x0200;
  machine.bus.memory[0x0201] = 0x08;
  machine.bus.a = true;
  machine.run({0x05, 0x08, 0x08}, 2);
  CHECK(machine.bus.interrupts == 0); // the instruction after IEN runs first
  CHECK(machine.cpu.step() == 7 + 5);
  CHECK(machine.bus.interrupts == 1);
  CHECK(machine.cpu.P[3] == 2);
  CHECK(machine.cpu.next_pc() == 0x0202);
  CHECK((machine.cpu.SR & 0x08) == 0);
}

TEST_CASE("SC/MP: the disassembler", "[scmp]") {
  const auto text = [](std::initializer_list<std::uint8_t> code) {
    const std::vector<std::uint8_t> bytes(code);
    return disassemble_scmp(0x0F20, [&](std::uint16_t address) { return bytes[address - 0x0F20u]; }).text;
  };
  CHECK(text({0xC4, 0x0D}) == "LDI 0Dh");
  CHECK(text({0xC5, 0x01}) == "LD @1(P1)");
  CHECK(text({0xC0, 0x10}) == "LD 0F31h");
  CHECK(text({0xCA, 0x80}) == "ST E(P2)");
  CHECK(text({0x9C, 0xFE}) == "JNZ 0F20h");
  CHECK(text({0x8F, 0x20}) == "DLY 20h");
  CHECK(text({0x3F}) == "XPPC P3");
  CHECK(text({0x78}) == "CAE");
  CHECK(text({0x20}) == "DB 20h");
  CHECK(text({0xCC, 0x00}) == "DB CCh");
}
