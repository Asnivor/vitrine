// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1801VM2: the factory's test of the PDP-11's instructions, the instructions and the HALT mode that it adds to the
// 1801VM1, its interrupts, and the times of the instructions measured on UKNCs.

#include "devices/cpu/k1801vm1/pdp11_disassembler.h"
#include "devices/cpu/k1801vm2/k1801vm2.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::uint16_t kProgram = 0001000;
constexpr std::uint16_t kStack = 0000600;
constexpr std::uint16_t kEndOfRam = 0160000;
constexpr std::uint16_t kTerminalStatus = 0177564;
constexpr std::uint16_t kTerminalOutput = 0177566;
constexpr std::uint16_t kHaltVector = 0160170;
constexpr std::uint16_t kHaltRoutine = 0003000;

// 56K of memory for both modes, a terminal in the USER mode's space and memory in its place in the HALT mode's.
struct Board {
  static constexpr std::uint16_t kSelect = 0160000;

  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x10000);
  std::string output;
  std::uint8_t requests = 0;
  std::uint16_t vector = 0;
  int resets = 0;
  int slowness = 0; // of every bus cycle

  [[nodiscard]] std::uint16_t word(std::size_t address) const {
    return static_cast<std::uint16_t>(ram[address] | (ram[address + 1] << 8));
  }
  void put(std::size_t address, std::initializer_list<int> words) {
    for (const int value : words) {
      ram[address] = static_cast<std::uint8_t>(value & 0xFF);
      ram[address + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
      address += 2;
    }
  }

  bool read_word(std::uint16_t address, bool halt, std::uint16_t& value) {
    if (address < kEndOfRam || halt) {
      value = word(address);
      return true;
    }
    constexpr std::uint16_t kReady = 0200;
    value = address == kTerminalStatus ? kReady : std::uint16_t{0};
    return address == kTerminalStatus || address == kTerminalOutput;
  }
  bool write_word(std::uint16_t address, bool halt, std::uint16_t value) {
    if (address < kEndOfRam || halt) {
      put(address, {value});
      return true;
    }
    return write_byte(address, halt, static_cast<std::uint8_t>(value & 0xFF));
  }
  bool write_byte(std::uint16_t address, bool halt, std::uint8_t value) {
    if (address < kEndOfRam || halt) {
      ram[address] = value;
      return true;
    }
    if (address == kTerminalOutput) {
      output += static_cast<char>(value);
    }
    return address == kTerminalStatus || address == kTerminalOutput;
  }
  [[nodiscard]] int bus_time(std::uint16_t /*address*/, bool /*halt*/, K1801Vm2Cycle /*cycle*/) const {
    return slowness;
  }
  [[nodiscard]] std::uint8_t interrupt_requests() const { return requests; }
  std::uint16_t take_interrupt(K1801Vm2Request request) {
    requests = static_cast<std::uint8_t>(requests & ~request);
    return vector;
  }
  void bus_reset() { ++resets; }
  void instruction(std::uint16_t /*pc*/) {}
};
using Cpu = K1801Vm2<Board>;

struct Machine {
  Board board;
  Cpu cpu{board};

  // Starts a program in the USER mode with interrupts let in.
  explicit Machine(std::initializer_list<int> program) {
    board.put(0160000, {kProgram, 0});
    board.put(kHaltVector, {kHaltRoutine, 0600});
    board.put(kProgram, program);
    cpu.power_on();
    cpu.step();
    cpu.set_register(Cpu::kStackPointer, kStack);
  }
  void step(int count = 1) {
    for (int index = 0; index < count; ++index) {
      cpu.step();
    }
  }
  [[nodiscard]] int flags() const { return cpu.psw() & 017; }
  [[nodiscard]] int timed_step() {
    const std::int64_t before = cpu.time();
    cpu.step();
    return static_cast<int>(cpu.time() - before);
  }
};

// The low bits of PSW.
constexpr int kC = Cpu::kCarry;
constexpr int kV = Cpu::kOverflow;
constexpr int kZ = Cpu::kZero;
constexpr int kN = Cpu::kNegative;

} // namespace

TEST_CASE("1801VM2 passes the factory's test of the PDP-11's instructions (local)", "[k1801vm2][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/bk0010/pdp11-tests/791401.bin";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("The test program is missing: " << path.string());
  }
  const std::vector<char> program((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  constexpr std::uint16_t kEntry = 0200;
  Machine machine({});
  std::ranges::transform(program, machine.board.ram.begin(),
                         [](char value) { return static_cast<std::uint8_t>(value); });
  machine.cpu.continue_at(kEntry, 0);
  const std::string line = "\r\n\x0Ek prohod"; // in the other alphabet: "K PROCHOD", the end of a pass
  constexpr int kMostSteps = 200'000;
  for (int count = 0; count < kMostSteps && !machine.cpu.halt_mode() && machine.board.output.size() < line.size();
       ++count) {
    machine.step();
  }
  INFO("part " << machine.board.word(0404) << ", failure " << machine.board.word(0402));
  CHECK_FALSE(machine.cpu.halt_mode());
  CHECK(machine.board.output == line);
}

TEST_CASE("1801VM2 multiplies and divides", "[k1801vm2]") {
  Machine machine({0070201, 0071402, 0071402}); // MUL R1,R2; DIV R2,R4 twice
  auto& cpu = machine.cpu;
  cpu.set_register(1, static_cast<std::uint16_t>(-300));
  cpu.set_register(2, 700);
  CHECK(machine.timed_step() == 192);
  CHECK(((cpu.register_value(2) << 16) | cpu.register_value(3)) == -210000);
  CHECK(machine.flags() == (kN | kC)); // it doesn't fit in 16 bits
  cpu.set_register(2, 10);
  cpu.set_register(4, 0xFFFF);
  cpu.set_register(5, static_cast<std::uint16_t>(-1234));
  CHECK(machine.timed_step() == 256);
  CHECK(cpu.register_value(4) == static_cast<std::uint16_t>(-123));
  CHECK(cpu.register_value(5) == static_cast<std::uint16_t>(-4)); // the remainder has the dividend's sign
  CHECK(machine.flags() == kN);
  cpu.set_register(2, 0);
  machine.step();
  CHECK(machine.flags() == (kV | kC));
}

TEST_CASE("1801VM2 shifts by a count", "[k1801vm2]") {
  Machine machine({0072001, 0072001, 0073201, 0073301}); // ASH R1,R0 twice; ASHC R1,R2; ASHC R1,R3
  auto& cpu = machine.cpu;
  cpu.set_register(0, 0x4001);
  cpu.set_register(1, 2);
  CHECK(machine.timed_step() == 48 + 2 * 8);
  CHECK(cpu.register_value(0) == 0x0004);
  CHECK(machine.flags() == (kV | kC)); // the sign changed on the way
  cpu.set_register(0, 0x8004);
  cpu.set_register(1, 075); // three to the right
  CHECK(machine.timed_step() == 48 + 2 * 8);
  CHECK(cpu.register_value(0) == 0xF000);
  CHECK(machine.flags() == (kN | kC));
  cpu.set_register(2, 0x0001);
  cpu.set_register(3, 0x8000);
  cpu.set_register(1, 1);
  machine.step();
  CHECK(cpu.register_value(2) == 3);
  CHECK(cpu.register_value(3) == 0);
  CHECK(machine.flags() == 0);
  cpu.set_register(3, 0x0001); // an odd register is both halves
  cpu.set_register(1, 077);
  machine.step();
  CHECK((machine.flags() & kC) != 0);
}

TEST_CASE("1801VM2 enters and leaves the HALT mode", "[k1801vm2]") {
  Machine machine({0000000, 0000240}); // HALT; NOP
  auto& board = machine.board;
  auto& cpu = machine.cpu;
  board.put(kHaltRoutine, {0000022, 0000024, 0000012}); // RCPC; RCPS; START
  machine.step(2);
  CHECK(cpu.halt_mode());
  CHECK(cpu.instruction_address() == kHaltRoutine);
  CHECK(cpu.register_value(Cpu::kStackPointer) == kStack); // nothing on the stack
  machine.step();
  CHECK(cpu.register_value(0) == kProgram + 2);
  machine.step();
  CHECK(cpu.register_value(0) == 0);
  machine.step();
  CHECK_FALSE(cpu.halt_mode());
  CHECK(cpu.instruction_address() == kProgram + 2);
}

TEST_CASE("1801VM2 has the HALT line's trap whatever the priority", "[k1801vm2]") {
  Machine machine({0000240, 0000240});
  machine.cpu.set_psw(Cpu::kPriority);
  machine.board.requests = kVm2Halt;
  machine.step();
  CHECK(machine.cpu.halt_mode());
  machine.board.put(kHaltRoutine, {0000240});
  machine.step(); // and not again inside it
  CHECK(machine.cpu.instruction_address() == kHaltRoutine + 2);
}

TEST_CASE("1801VM2 takes interrupts in their order", "[k1801vm2]") {
  Machine machine({0000240});
  auto& board = machine.board;
  auto& cpu = machine.cpu;
  board.put(0100, {0002000, 0200});
  board.put(0060, {0002100, 0200});
  board.put(0002000, {0106427, 0}); // MTPS #0
  board.put(0002100, {0000002});    // RTI
  board.vector = 0060;
  board.requests = kVm2Event | kVm2Vectored;
  machine.step();
  CHECK(cpu.instruction_address() == 0002000);
  CHECK(board.word(kStack - 4) == kProgram);
  machine.step(2);
  CHECK(cpu.instruction_address() == 0002100);
  machine.step();
  CHECK(cpu.instruction_address() == 0002004);
  CHECK(board.requests == 0);
}

TEST_CASE("1801VM2 traps where nothing replies", "[k1801vm2]") {
  Machine machine({0005737, 0170000}); // TST @#170000
  machine.board.put(0004, {0002000, 0});
  machine.step(2);
  CHECK(machine.cpu.instruction_address() == 0002000);
  CHECK(machine.board.word(kStack - 4) == kProgram + 4);
}

TEST_CASE("1801VM2 instructions take the times measured on a UKNC", "[k1801vm2]") {
  struct Case {
    std::array<int, 3> code;
    int half_clocks;
  };
  const std::vector<Case> cases = {
      {{0010203}, 25},                    // MOV R2,R3
      {{0000240}, 28},                    // NOP
      {{0011203}, 66},                    // MOV (R2),R3
      {{0077201}, 60},                    // SOB
      {{0000400}, 50},                    // BR
      {{0001400}, 26},                    // BEQ, not taken
      {{0000112}, 70},                    // JMP (R2)
      {{0060203}, 25},                    // ADD R2,R3
      {{0016203, 0000002}, 94},           // MOV 2(R2),R3
      {{0013737, 0002000, 0002002}, 160}, // MOV @#2000,@#2002
  };
  for (const Case& entry : cases) {
    Machine machine({entry.code[0], entry.code[1], entry.code[2]});
    machine.cpu.set_register(2, 0002000);
    INFO("code " << entry.code[0]);
    CHECK(machine.timed_step() == entry.half_clocks);
  }
}

TEST_CASE("1801VM2 waits for slow memory", "[k1801vm2]") {
  Machine machine({0010203, 0011203});
  machine.board.slowness = 40;
  machine.cpu.set_register(2, 0002000);
  CHECK(machine.timed_step() == 40); // one word fetched
  CHECK(machine.timed_step() == 80);
}

TEST_CASE("PDP-11 disassembler knows the 1801VM2's own codes", "[k1801vm2]") {
  const auto text = [](int code, Pdp11Codes codes) {
    const auto peek = [code](std::uint16_t address) {
      return static_cast<std::uint8_t>((address & 1) != 0 ? code >> 8 : code & 0xFF);
    };
    return disassemble_pdp11(0, peek, codes).text;
  };
  CHECK(text(0070201, Pdp11Codes::Vm2) == "MUL R1,R2");
  CHECK(text(0072001, Pdp11Codes::Vm2) == "ASH R1,R0");
  CHECK(text(0000022, Pdp11Codes::Vm2) == "RCPC");
  CHECK(text(0072001, Pdp11Codes::Vm1) != "ASH R1,R0");
}

TEST_CASE("1801VM2 powers on with every register clear and all status set", "[k1801vm2]") {
  Board board;
  Cpu cpu(board);
  cpu.power_on();
  // HALT, priority and all three arithmetic flags plus carry and trace are set at start.
  CHECK(cpu.psw() == 0x01FF);
  CHECK(cpu.halt_mode());
  CHECK(cpu.waiting() == false);
  for (int register_number = 0; register_number < 8; ++register_number) {
    CHECK(cpu.register_value(register_number) == 0);
  }
}

TEST_CASE("1801VM2 MOVB sign extends to a register and preserves carry", "[k1801vm2]") {
  Machine machine({0110203, 0000240}); // MOVB R2,R3; NOP
  auto& cpu = machine.cpu;
  cpu.set_register(2, 0x0080);
  cpu.set_psw(Cpu::kCarry);
  machine.step();
  // A negative byte is sign extended in R3, and byte MOV preserves the carry bit.
  CHECK(cpu.register_value(3) == 0xFF80);
  CHECK(machine.flags() == (kN | kC));
}
