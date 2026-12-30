// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/upd7801/upd7801.h"
#include "devices/cpu/upd7801/upd7801_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

struct Board {
  std::array<std::uint8_t, 0x10000> memory{};
  std::array<std::uint8_t, 3> pins{};
  std::array<std::uint8_t, 3> latches{};
  std::vector<bool> sent;
  using Cpu = devices::Upd7801<Board>;
  Cpu cpu{*this};

  Board() { cpu.reset(); }
  explicit Board(std::initializer_list<int> program) : Board() { put(0, program); }
  void put(std::size_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  int run(int instructions) {
    int states = 0;
    for (int count = 0; count < instructions; ++count) {
      states += cpu.execute();
    }
    return states;
  }

  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t read_port(Cpu::Port port) { return pins[port]; }
  void write_port(Cpu::Port port, std::uint8_t value) { latches[port] = value; }
  void serial_out(bool level) { sent.push_back(level); }
};
using Cpu = Board::Cpu;

} // namespace

TEST_CASE("uPD7801: a skipped instruction is passed over whole and takes its time", "[upd7801]") {
  Board board({0x69, 0x12,       // MVI A,12
               0x77, 0x12,       // EQI A,12: skips
               0x44, 0x34, 0x12, // CALL 1234
               0x6A, 0x55});     // MVI B,55
  CHECK(board.run(2) == 14);
  CHECK((board.cpu.psw & Cpu::kSkip) != 0);
  CHECK(board.run(1) == 16);
  CHECK(board.cpu.pc == 7);
  CHECK((board.cpu.psw & Cpu::kSkip) == 0);
  board.run(1);
  CHECK(board.cpu.r[Cpu::B] == 0x55);
}

TEST_CASE("uPD78C06: its times, and the timer that turns a pin", "[upd7801][gamepock]") {
  struct Machine {
    std::array<std::uint8_t, 0x10000> memory{};
    std::vector<int> turns;
    int states = 0;
    devices::Upd78c06<Machine> cpu{*this};

    std::uint8_t read(std::uint16_t address) { return memory[address]; }
    void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
    std::uint8_t read_port(int /*port*/) { return 0xFF; }
    void write_port(int /*port*/, std::uint8_t /*value*/) {}
    void serial_out(bool /*level*/) {}
    void timer_out(bool /*level*/) { turns.push_back(states); }
  };
  Machine machine;
  constexpr std::array<std::uint8_t, 13> kProgram = {0x69, 0x0A, 0x4D, 0xC6,  // MVI A,0A; MOV TM0,A
                                                     0x69, 0x00, 0x4D, 0xC9,  // MVI A,0; MOV TMM,A
                                                     0x19, 0x54, 0x09, 0x00}; // STM; JMP 0009
  for (std::size_t at = 0; at < kProgram.size(); ++at) {
    machine.memory[at] = kProgram[at];
  }
  machine.cpu.reset();
  for (int count = 0; count < 5; ++count) {
    machine.states += machine.cpu.execute();
  }
  CHECK(machine.states == 11 + 14 + 11 + 14 + 6);
  for (int count = 0; count < 100; ++count) {
    machine.states += machine.cpu.execute(); // JMP takes 16
  }
  REQUIRE(machine.turns.size() >= 10);
  CHECK(machine.turns[9] - machine.turns[1] == 8 * 80);
}

TEST_CASE("uPD7801: of several loads of A or HL in a row the first counts", "[upd7801]") {
  Board board({0x69, 0x01, 0x69, 0x02,             // MVI A twice
               0x34, 0x11, 0x11, 0x34, 0x22, 0x22, // LXI H twice
               0x6A, 0x00, 0x34, 0x33, 0x33});     // and once more after another instruction
  board.run(4);
  CHECK(board.cpu.r[Cpu::A] == 0x01);
  CHECK(board.cpu.r[Cpu::H] == 0x11);
  board.run(2);
  CHECK(board.cpu.r[Cpu::H] == 0x33);
}

TEST_CASE("uPD7801: comparisons skip and leave the register alone", "[upd7801]") {
  Board board({0x69, 0x40, 0x27, 0x3F, // GTI A,3F: greater, skips
               0x00, 0x27, 0x40,       // NOP; GTI A,40: not greater
               0x37, 0x41,             // LTI A,41: less, skips
               0x00, 0x26, 0xC0,       // NOP; ADINC A,C0: a carry, doesn't skip
               0x00});
  board.run(2);
  CHECK((board.cpu.psw & Cpu::kSkip) != 0);
  board.run(2);
  CHECK((board.cpu.psw & Cpu::kSkip) == 0);
  board.run(1);
  CHECK((board.cpu.psw & Cpu::kSkip) != 0);
  CHECK(board.cpu.r[Cpu::A] == 0x40);
  board.run(2);
  CHECK(board.cpu.r[Cpu::A] == 0x00);
  CHECK((board.cpu.psw & Cpu::kSkip) == 0);
  CHECK((board.cpu.psw & (Cpu::kZero | Cpu::kCarry)) == (Cpu::kZero | Cpu::kCarry));
}

TEST_CASE("uPD7801: DCR skips as it passes zero and BLOCK copies C and one more", "[upd7801]") {
  Board board({0x6B, 0x03,       // MVI C,03
               0x24, 0x00, 0x20, // LXI D,2000
               0x34, 0x00, 0x30, // LXI H,3000
               0x31,             // BLOCK
               0x6B, 0x00,       // MVI C,00
               0x53});           // DCR C
  board.put(0x3000, {1, 2, 3, 4, 5});
  board.run(3 + 4);
  CHECK(board.cpu.pc == 9);
  CHECK(board.memory[0x2003] == 4);
  CHECK(board.memory[0x2004] == 0);
  CHECK((board.cpu.psw & Cpu::kCarry) != 0);
  board.run(2);
  CHECK(board.cpu.r[Cpu::C] == 0xFF);
  CHECK((board.cpu.psw & Cpu::kSkip) != 0);
}

TEST_CASE("uPD7801: the timer interrupts, EI waits an instruction and SKIT looks at the masked", "[upd7801]") {
  Board board({0x04, 0x00, 0x80, // LXI SP,8000
               0x69, 0x00,       // MVI A,00
               0x4D, 0xC6,       // MOV TM0,A
               0x69, 0x00,       // MVI A,00
               0x4D, 0xC7,       // MOV TM1,A
               0x69, 0x1D,       // MVI A,1D: all masked but the timer
               0x4D, 0xC3,       // MOV MK,A
               0x19,             // STM: 8 states
               0x48, 0x20,       // EI
               0x00, 0x00, 0x00, 0x00});
  board.run(9);
  CHECK((board.cpu.requests() & Cpu::kIntT) != 0);
  CHECK(board.cpu.pc == 18);
  board.run(1);
  CHECK(board.cpu.pc == 0x0008);
  CHECK(board.memory[0x7FFE] == 0x00);
  CHECK(board.memory[0x7FFD] == 19);

  Board polled({0x48, 0x03, 0x00, 0x48, 0x03, 0x00}); // SKIT F2, twice
  polled.cpu.set_int2(true);                          // the mask register asks for a falling edge
  CHECK(polled.cpu.requests() == 0);
  polled.cpu.set_int2(false);
  CHECK(polled.cpu.requests() == Cpu::kInt2);
  polled.run(1);
  CHECK((polled.cpu.psw & Cpu::kSkip) != 0);
  CHECK(polled.cpu.requests() == 0);
  polled.run(2);
  CHECK((polled.cpu.psw & Cpu::kSkip) == 0);

  Board late({0x69, 0x3D, 0x4D, 0xC3, 0x4D, 0xC3}); // MVI A,3D; MOV MK,A, twice
  late.cpu.set_int2(true);
  late.run(2); // a rising edge is wanted now, and the pin is high
  CHECK(late.cpu.requests() == Cpu::kInt2);
}

TEST_CASE("uPD7801: the serial port takes and sends eight bits by an outside clock", "[upd7801]") {
  Board board({0x69, 0xA5,   // MVI A,A5
               0x4D, 0xC8,   // MOV S,A
               0x09,         // SIO
               0x4C, 0xC8}); // MOV A,S
  board.cpu.set_serial_clock(true);
  board.run(3);
  constexpr int kIncoming = 0x3C;
  for (int bit = 7; bit >= 0; --bit) {
    board.cpu.set_serial_clock(false);
    board.cpu.set_serial_in((kIncoming >> bit & 1) != 0);
    board.cpu.set_serial_clock(true);
  }
  CHECK(board.cpu.requests() == Cpu::kIntS);
  board.run(1);
  CHECK(board.cpu.r[Cpu::A] == kIncoming);
  CHECK(board.sent == std::vector<bool>{true, false, true, false, false, true, false, true});
}

TEST_CASE("uPD7801: each form of an instruction reads as NEC writes it, with its length", "[upd7801]") {
  struct Case {
    std::vector<std::uint8_t> bytes;
    std::string text;
  };
  const std::vector<Case> cases = {{{0x00}, "NOP"},
                                   {{0x69, 0x12}, "MVI  A,12"},
                                   {{0x0F}, "MOV  A,L"},
                                   {{0x1A}, "MOV  B,A"},
                                   {{0x34, 0x34, 0x12}, "LXI  H,1234"},
                                   {{0x2D}, "LDAX H+"},
                                   {{0x3A}, "STAX D"},
                                   {{0x05, 0x80, 0x01}, "ANIW 80,01"},
                                   {{0x55, 0x80, 0x01}, "OFFIW 80,01"},
                                   {{0x77, 0x7F}, "EQI  A,7F"},
                                   {{0x5B, 0x9A}, "BIT  3,9A"},
                                   {{0x7C, 0x56}, "CALF 0C56"},
                                   {{0x83}, "CALT 0086"},
                                   {{0xC2}, "JR   4003"},
                                   {{0xFE}, "JR   3FFF"},
                                   {{0x4F, 0xFE}, "JRE  4000"},
                                   {{0x48, 0x0E}, "PUSH VA"},
                                   {{0x48, 0x13}, "SKNIT F2"},
                                   {{0x4D, 0xC3}, "MOV  MK,A"},
                                   {{0x60, 0xFA}, "EQA  A,B"},
                                   {{0x64, 0x92, 0x08}, "XRI  PC,08"},
                                   {{0x70, 0x3E, 0x00, 0x20}, "SHLD 2000"},
                                   {{0x70, 0x69, 0x00, 0x36}, "MOV  A,3600"},
                                   {{0x70, 0xFD}, "EQAX H+"},
                                   {{0x74, 0xF8, 0x8D}, "EQAW 8D"},
                                   {{0x06}, "ILLEGAL"}};
  for (const Case& wanted : cases) {
    const auto peek = [&](std::uint16_t address) {
      const auto at = static_cast<std::size_t>(address - 0x4000);
      return at < wanted.bytes.size() ? wanted.bytes[at] : std::uint8_t{0};
    };
    const auto instruction = devices::disassemble_upd7801(0x4000, peek);
    CHECK(instruction.text == wanted.text);
    CHECK(static_cast<std::size_t>(instruction.length) == wanted.bytes.size());
  }
}
