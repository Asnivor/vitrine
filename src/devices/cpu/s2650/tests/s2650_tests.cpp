// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 2650's instructions, addressing, times and interrupt against Signetics' manual, and its disassembler.

#include "devices/cpu/s2650/s2650.h"
#include "devices/cpu/s2650/s2650_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <vector>

namespace {

using vitrine::devices::disassemble_s2650;
using vitrine::devices::S2650;

struct Bus {
  std::array<std::uint8_t, 32768> memory{};
  std::map<int, std::uint8_t> ports; // -1 is the control port and -2 the data port
  bool sense_level = false;
  bool flag = false;
  bool request = false;
  std::uint8_t vector = 0;
  int interrupts = 0;

  void instruction_start(std::uint16_t /*pc*/, bool interrupt) { interrupts += interrupt ? 1 : 0; }
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t read_port(int port) { return ports[port]; }
  void write_port(int port, std::uint8_t value) { ports[port] = value; }
  std::uint8_t read_control() { return ports[-1]; }
  void write_control(std::uint8_t value) { ports[-1] = value; }
  std::uint8_t read_data() { return ports[-2]; }
  void write_data(std::uint8_t value) { ports[-2] = value; }
  [[nodiscard]] bool sense() const { return sense_level; }
  void flag_changed(bool level) { flag = level; }
  [[nodiscard]] bool interrupt_request() const { return request; }
  [[nodiscard]] std::uint8_t interrupt_vector() const { return vector; }
};

struct Machine {
  Bus bus;
  S2650<Bus> cpu{bus};

  Machine() { cpu.power_on(); }
  int run(std::initializer_list<std::uint8_t> code, int instructions = 1, std::uint16_t address = 0x100) {
    std::copy(code.begin(), code.end(), bus.memory.begin() + address);
    cpu.PC = address;
    int clocks = 0;
    for (int count = 0; count < instructions; ++count) {
      clocks += cpu.step();
    }
    return clocks;
  }
  [[nodiscard]] int condition() const { return cpu.PSL >> 6; }
};

constexpr int kEqual = 0;
constexpr int kGreater = 1;
constexpr int kLess = 2;

} // namespace

TEST_CASE("2650: loads, stores and the condition code", "[s2650]") {
  Machine machine;
  CHECK(machine.run({0x05, 0x80}) == 6); // LODI,R1
  CHECK(machine.cpu.R[1] == 0x80);
  CHECK(machine.condition() == kLess);
  CHECK(machine.run({0x01}) == 6); // LODZ,R1
  CHECK(machine.cpu.R[0] == 0x80);
  CHECK(machine.run({0xC8, 0x10}) == 9); // STRR,R0
  CHECK(machine.bus.memory[0x112] == 0x80);
  machine.bus.memory[0x0F0] = 0x01;
  machine.run({0x0A, 0x6E}); // LODR,R2 back
  CHECK(machine.cpu.R[2] == 0x01);
  CHECK(machine.condition() == kGreater);
  machine.run({0x20}); // EORZ,R0
  CHECK(machine.cpu.R[0] == 0);
  CHECK(machine.condition() == kEqual);
}

TEST_CASE("2650: absolute, indexed and indirect addresses stay in their page", "[s2650]") {
  Machine machine;
  machine.bus.memory[0x2305] = 0x44;
  machine.cpu.R[3] = 4;
  CHECK(machine.run({0x0F, 0x23, 0x00}, 1, 0x2100) == 12); // LODA,R0 0300h,R3+
  CHECK(machine.cpu.R[3] == 5);
  CHECK(machine.cpu.R[0] == 0x44);
  machine.bus.memory[0x0400] = 0x23;
  machine.bus.memory[0x0401] = 0x01;
  CHECK(machine.run({0x0F, 0xC4, 0x00}) == 18); // LODA,R0 *0400h,R3-
  CHECK(machine.cpu.R[3] == 4);
  CHECK(machine.cpu.R[0] == 0x44);
  CHECK(machine.run({0xCF, 0x64, 0x10}) == 12); // STRA,R0 0410h,R3
  CHECK(machine.bus.memory[0x0414] == 0x44);
  // the program counter wraps within the page too
  machine.run({0xC0}, 1, 0x1FFF);
  CHECK(machine.cpu.PC == 0);
}

TEST_CASE("2650: addition and subtraction with their carries", "[s2650]") {
  Machine machine;
  using Cpu = S2650<Bus>;
  machine.cpu.R[1] = 0x7F;
  machine.run({0x85, 0x01});
  CHECK(machine.cpu.R[1] == 0x80);
  CHECK((machine.cpu.PSL & 0x3F) == (Cpu::kInterDigitCarry | Cpu::kOverflow));
  machine.run({0xA5, 0x81}); // SUBI borrows
  CHECK(machine.cpu.R[1] == 0xFF);
  CHECK((machine.cpu.PSL & Cpu::kCarry) == 0);
  machine.run({0x77, Cpu::kWithCarry, 0xA5, 0x01}, 2);
  CHECK(machine.cpu.R[1] == 0xFD);
  CHECK((machine.cpu.PSL & Cpu::kCarry) != 0);
  machine.run({0x85, 0x02});
  CHECK(machine.cpu.R[1] == 0x00);
  CHECK(machine.condition() == kEqual);
}

TEST_CASE("2650: a decimal sum is adjusted after 66h has gone in", "[s2650]") {
  Machine machine;
  machine.cpu.R[1] = 0x19;
  machine.cpu.R[2] = 0x28;
  // ADDI,R1 66h; ADDZ... on R1 by way of R0: LODZ,R1; ADDZ,R2; DAR,R0
  CHECK(machine.run({0x85, 0x66, 0x01, 0x82, 0x94}, 4) == 6 + 6 + 6 + 9);
  CHECK(machine.cpu.R[0] == 0x47);
}

TEST_CASE("2650: comparison is by sign unless COM is set", "[s2650]") {
  Machine machine;
  machine.cpu.R[1] = 0x80;
  machine.run({0xE5, 0x01});
  CHECK(machine.condition() == kLess);
  machine.run({0x77, 0x02, 0xE5, 0x01}, 2);
  CHECK(machine.condition() == kGreater);
  machine.run({0xF5, 0x81}); // TMI
  CHECK(machine.condition() == kLess);
  machine.run({0xF5, 0x80});
  CHECK(machine.condition() == kEqual);
}

TEST_CASE("2650: rotates, with and without the carry", "[s2650]") {
  Machine machine;
  machine.cpu.R[1] = 0x81;
  machine.run({0xD1});
  CHECK(machine.cpu.R[1] == 0x03);
  machine.run({0x51});
  CHECK(machine.cpu.R[1] == 0x81);
  machine.run({0x77, 0x08, 0xD1}, 2);
  CHECK(machine.cpu.R[1] == 0x02);
  CHECK((machine.cpu.PSL & 1) == 1);
  machine.run({0x51});
  CHECK(machine.cpu.R[1] == 0x81);
  CHECK((machine.cpu.PSL & 1) == 0);
}

TEST_CASE("2650: branches, subroutines and the return stack", "[s2650]") {
  Machine machine;
  CHECK(machine.run({0x1B, 0x7E}) == 9); // BCTR,UN onto itself
  CHECK(machine.cpu.PC == 0x100);
  CHECK(machine.run({0x3F, 0x23, 0x45}) == 9); // BSTA,UN
  CHECK(machine.cpu.PC == 0x2345);
  CHECK((machine.cpu.psu() & 7) == 1);
  CHECK(machine.run({0x17}, 1, 0x2345) == 9);
  CHECK(machine.cpu.PC == 0x103);
  CHECK((machine.cpu.psu() & 7) == 0);

  machine.cpu.R[2] = 1;
  machine.run({0xFA, 0x10}); // BDRR to zero falls through
  CHECK(machine.cpu.PC == 0x102);
  machine.run({0xDA, 0x10}); // BIRR
  CHECK(machine.cpu.PC == 0x112);
  machine.cpu.R[3] = 0x20;
  machine.run({0x9F, 0x40, 0x00}); // BXA
  CHECK(machine.cpu.PC == 0x4020);
  machine.bus.memory[0x1FF0] = 0x12;
  machine.bus.memory[0x1FF1] = 0x34;
  CHECK(machine.run({0xBB, 0xF0}) == 15); // ZBSR indirect, below address zero
  CHECK(machine.cpu.PC == 0x1234);
}

TEST_CASE("2650: the two register sets, the flag, the sense line and I/O", "[s2650]") {
  Machine machine;
  machine.cpu.R[1] = 0x11;
  machine.run({0x77, 0x10, 0x05, 0x22}, 2);
  CHECK(machine.cpu.R[1] == 0x22);
  machine.run({0x75, 0x10});
  CHECK(machine.cpu.R[1] == 0x11);

  machine.run({0x76, 0x40});
  CHECK(machine.bus.flag);
  machine.bus.sense_level = true;
  machine.run({0x12});
  CHECK(machine.cpu.R[0] == 0xC0);
  machine.run({0x74, 0x40});
  CHECK_FALSE(machine.bus.flag);
  machine.run({0xB4, 0x80});
  CHECK(machine.condition() == kEqual);

  machine.run({0xD5, 0xF9, 0xF1, 0xB1}, 3);
  CHECK(machine.bus.ports == std::map<int, std::uint8_t>{{-2, 0x11}, {-1, 0x11}, {0xF9, 0x11}});
  machine.bus.ports[0x07] = 0x81;
  CHECK(machine.run({0x56, 0x07}) == 9);
  CHECK(machine.cpu.R[2] == 0x81);
}

TEST_CASE("2650: an interrupt is a call that ends a halt", "[s2650]") {
  Machine machine;
  machine.run({0x40});
  CHECK(machine.cpu.Halted);
  CHECK(machine.cpu.step() == 3);
  machine.bus.memory[0x0007] = 0x02;
  machine.bus.memory[0x0008] = 0x00;
  machine.bus.memory[0x0200] = 0x37; // RETE,UN
  machine.bus.vector = 0x87;
  machine.bus.request = true;
  CHECK(machine.cpu.step() == 9 + 6 + 9);
  CHECK(machine.bus.interrupts == 1);
  CHECK_FALSE(machine.cpu.Halted);
  CHECK(machine.cpu.PC == 0x101);
  CHECK((machine.cpu.psu() & 0x20) == 0);
}

TEST_CASE("2650: the disassembler", "[s2650]") {
  const auto text = [](std::initializer_list<std::uint8_t> code) {
    const std::vector<std::uint8_t> bytes(code);
    return disassemble_s2650(0x2100, [&](std::uint16_t address) { return bytes[address - 0x2100u]; }).text;
  };
  CHECK(text({0x05, 0x0D}) == "LODI,R1 0Dh");
  CHECK(text({0xCF, 0xAF, 0x21}) == "STRA,R0 *2F21h,R3+");
  CHECK(text({0x1B, 0x7E}) == "BCTR,UN 2100h");
  CHECK(text({0x5D, 0x01, 0x23}) == "BRNA,R1 0123h");
  CHECK(text({0xBB, 0xF0}) == "ZBSR *1FF0h");
  CHECK(text({0xBF, 0x40, 0x00}) == "BSXA 4000h,R3");
  CHECK(text({0x77, 0x08}) == "PPSL 08h");
  CHECK(text({0x92}) == "LPSU");
  CHECK(text({0x40}) == "HALT");
  CHECK(text({0xC4}) == "DB C4h");
}
