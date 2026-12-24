// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CDP1802: every instruction against RCA's MPM-201, the machine cycles each takes and their states, DMA and
// interrupts, the CLEAR and WAIT lines, and the disassembler.

#include "devices/cpu/cdp1802/cdp1802.h"
#include "devices/cpu/cdp1802/cdp1802_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::Cdp1802;
using vitrine::devices::Cdp1802Mode;
using vitrine::devices::Cdp1802State;

struct Bus {
  std::array<std::uint8_t, 65536> memory{};
  std::vector<Cdp1802State> states;
  std::array<bool, 4> flags{};
  std::array<std::uint8_t, 8> inputs{};
  std::vector<std::pair<int, std::uint8_t>> outputs;
  std::function<void()> on_output;
  std::vector<std::uint8_t> displayed;
  std::uint8_t switches = 0;
  int dma_in_left = 0;
  int dma_out_left = 0;
  bool interrupt = false;
  bool q = false;
  int interrupts_started = 0;

  void machine_cycle(Cdp1802State state) { states.push_back(state); }
  void instruction_start(std::uint16_t /*pc*/, bool from_interrupt) { interrupts_started += from_interrupt ? 1 : 0; }
  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t input(int port) { return inputs[static_cast<std::size_t>(port)]; }
  void output(int port, std::uint8_t value) {
    outputs.emplace_back(port, value);
    if (on_output) {
      on_output();
    }
  }
  std::uint8_t dma_in() {
    --dma_in_left;
    return switches;
  }
  void dma_out(std::uint8_t value) {
    --dma_out_left;
    displayed.push_back(value);
  }
  bool dma_in_request() const { return dma_in_left > 0; }
  bool dma_out_request() const { return dma_out_left > 0; }
  bool interrupt_request() const { return interrupt; }
  bool flag(int line) const { return flags[static_cast<std::size_t>(line)]; }
  void q_changed(bool level) { q = level; }
};

struct Machine {
  Bus bus;
  Cdp1802<Bus> cpu{bus};

  explicit Machine(std::initializer_list<std::uint8_t> program, std::uint16_t at = 0) {
    cpu.power_on();
    cpu.set_mode(Cdp1802Mode::Run);
    cpu.cycle(); // the initialisation cycle
    std::uint16_t address = at;
    for (const std::uint8_t byte : program) {
      bus.memory[address++] = byte;
    }
    cpu.R[0] = at;
    bus.states.clear();
  }
  // Runs whole instructions and returns the machine cycles taken.
  int run(int instructions = 1) {
    const std::size_t before = bus.states.size();
    for (int index = 0; index < instructions; ++index) {
      cpu.cycle();
      while (cpu.executing()) {
        cpu.cycle();
      }
    }
    return static_cast<int>(bus.states.size() - before);
  }
};

struct Arithmetic {
  std::uint8_t opcode;
  std::uint8_t d;
  std::uint8_t operand;
  bool carry;
  std::uint8_t result;
  bool carry_out;
};

} // namespace

TEST_CASE("CDP1802 arithmetic and logic", "[cdp1802]") {
  // the memory forms, with their immediate twins (8 above)
  static constexpr Arithmetic kCases[] = {
      {0xF0, 0x12, 0x34, false, 0x34, false},                                        // LDX
      {0xF1, 0x12, 0x34, true, 0x36, true},                                          // OR
      {0xF2, 0x12, 0x34, false, 0x10, false},                                        // AND
      {0xF3, 0x12, 0x34, false, 0x26, false},                                        // XOR
      {0xF4, 0xF0, 0x20, false, 0x10, true},                                         // ADD
      {0xF4, 0x10, 0x20, true, 0x30, false},                                         // which doesn't take the carry
      {0xF5, 0x10, 0x42, false, 0x32, true},                                         // SD: M - D
      {0xF5, 0x42, 0x10, true, 0xCE, false},                                         // borrowed
      {0xF7, 0x42, 0x10, false, 0x32, true},                                         // SM: D - M
      {0xF7, 0x10, 0x42, true, 0xCE, false},  {0x74, 0xF0, 0x0F, true, 0x00, true},  // ADC
      {0x74, 0x10, 0x0F, false, 0x1F, false}, {0x75, 0x40, 0x41, false, 0x00, true}, // SDB, with a borrow
      {0x75, 0x41, 0x40, true, 0xFF, false},  {0x77, 0x41, 0x40, false, 0x00, true}, // SMB
      {0x77, 0x40, 0x40, false, 0xFF, false}, {0x77, 0x40, 0x40, true, 0x00, true},
  };
  for (const Arithmetic& test : kCases) {
    for (const bool immediate : {false, true}) {
      const auto opcode = static_cast<std::uint8_t>(test.opcode + (immediate ? 8 : 0));
      INFO("opcode " << static_cast<int>(opcode) << " D " << static_cast<int>(test.d));
      Machine machine({opcode, test.operand});
      machine.bus.memory[0x1234] = test.operand;
      machine.cpu.X = 5;
      machine.cpu.R[5] = 0x1234;
      machine.cpu.D = test.d;
      machine.cpu.DF = test.carry;
      CHECK(machine.run() == 2);
      CHECK(machine.cpu.D == test.result);
      CHECK(machine.cpu.DF == test.carry_out);
      CHECK(machine.cpu.pc() == (immediate ? 2 : 1));
      CHECK(machine.cpu.R[5] == 0x1234);
    }
  }
}

TEST_CASE("CDP1802 shifts", "[cdp1802]") {
  static constexpr Arithmetic kCases[] = {
      {0xF6, 0x81, 0, true, 0x40, true},                                      // SHR
      {0x76, 0x81, 0, true, 0xC0, true},                                      // SHRC
      {0x76, 0x80, 0, false, 0x40, false}, {0xFE, 0x81, 0, true, 0x02, true}, // SHL
      {0x7E, 0x81, 0, true, 0x03, true},                                      // SHLC
      {0x7E, 0x01, 0, false, 0x02, false},
  };
  for (const Arithmetic& test : kCases) {
    INFO("opcode " << static_cast<int>(test.opcode));
    Machine machine({test.opcode});
    machine.cpu.D = test.d;
    machine.cpu.DF = test.carry;
    CHECK(machine.run() == 2);
    CHECK(machine.cpu.D == test.result);
    CHECK(machine.cpu.DF == test.carry_out);
  }
}

TEST_CASE("CDP1802 registers and memory", "[cdp1802]") {
  SECTION("INC, DEC and the halves") {
    Machine machine({0x17, 0x28, 0x87, 0x97, 0xA9, 0xB9, 0x60});
    machine.cpu.R[7] = 0x12FF;
    machine.cpu.R[8] = 0x0000;
    machine.cpu.X = 7;
    machine.run(2);
    CHECK(machine.cpu.R[7] == 0x1300);
    CHECK(machine.cpu.R[8] == 0xFFFF);
    machine.run();
    CHECK(machine.cpu.D == 0x00);
    machine.run();
    CHECK(machine.cpu.D == 0x13);
    machine.run(2);
    CHECK(machine.cpu.R[9] == 0x1313);
    machine.run();
    CHECK(machine.cpu.R[7] == 0x1301); // IRX
  }
  SECTION("loads and stores") {
    Machine machine({0x04, 0x44, 0x54, 0x73, 0x72});
    machine.bus.memory[0x2000] = 0xAB;
    machine.cpu.R[4] = 0x2000;
    machine.cpu.R[6] = 0x3000;
    machine.cpu.X = 6;
    machine.run();
    CHECK(machine.cpu.D == 0xAB); // LDN
    CHECK(machine.cpu.R[4] == 0x2000);
    machine.run(2); // LDA, STR
    CHECK(machine.cpu.R[4] == 0x2001);
    CHECK(machine.bus.memory[0x2001] == 0xAB);
    machine.run(); // STXD
    CHECK(machine.bus.memory[0x3000] == 0xAB);
    CHECK(machine.cpu.R[6] == 0x2FFF);
    machine.bus.memory[0x2FFF] = 0x77;
    machine.run(); // LDXA
    CHECK(machine.cpu.D == 0x77);
    CHECK(machine.cpu.R[6] == 0x3000);
  }
  SECTION("SEP and SEX") {
    Machine machine({0xE9, 0xD3});
    machine.cpu.R[3] = 0x4000;
    machine.run(2);
    CHECK(machine.cpu.X == 9);
    CHECK(machine.cpu.P == 3);
    CHECK(machine.cpu.pc() == 0x4000);
    CHECK(machine.cpu.R[0] == 2);
  }
  SECTION("MARK, SAV, RET and DIS") {
    Machine machine({0x79, 0x78, 0x70});
    machine.cpu.X = 5;
    machine.cpu.R[2] = 0x1000;
    machine.run(); // MARK
    CHECK(machine.cpu.T == 0x50);
    CHECK(machine.bus.memory[0x1000] == 0x50);
    CHECK(machine.cpu.R[2] == 0x0FFF);
    CHECK(machine.cpu.X == 0);
    machine.cpu.X = 2;
    machine.run(); // SAV
    CHECK(machine.bus.memory[0x0FFF] == 0x50);
    machine.bus.memory[0x0FFF] = 0x43;
    machine.cpu.IE = false;
    machine.run(); // RET
    CHECK(machine.cpu.X == 4);
    CHECK(machine.cpu.P == 3);
    CHECK(machine.cpu.IE);
    CHECK(machine.cpu.R[2] == 0x1000);

    Machine disable({0x71, 0x20});
    disable.run(); // DIS with X = P takes the byte after it
    CHECK_FALSE(disable.cpu.IE);
    CHECK(disable.cpu.X == 2);
    CHECK(disable.cpu.P == 0);
    CHECK(disable.cpu.pc() == 2);
  }
}

TEST_CASE("CDP1802 branches", "[cdp1802]") {
  SECTION("short branches stay in the page of their address byte") {
    Machine machine({0x30, 0x40}, 0x12FF);
    CHECK(machine.run() == 2);
    CHECK(machine.cpu.pc() == 0x1340);
  }
  SECTION("every short condition") {
    struct Condition {
      std::uint8_t opcode;
      bool q, zero, carry;
      int flag; // the line pulled low, or -1
      bool taken;
    };
    static constexpr Condition kConditions[] = {
        {0x38, true, true, true, 0, false},    {0x31, true, false, false, -1, true},
        {0x39, true, false, false, -1, false}, {0x32, false, true, false, -1, true},
        {0x3A, false, true, false, -1, false}, {0x33, false, false, true, -1, true},
        {0x3B, false, false, true, -1, false}, {0x34, false, false, false, 0, true},
        {0x3C, false, false, false, 0, false}, {0x35, false, false, false, 1, true},
        {0x36, false, false, false, 2, true},  {0x37, false, false, false, 3, true},
        {0x3F, false, false, false, 2, true},
    };
    for (const Condition& test : kConditions) {
      INFO("opcode " << static_cast<int>(test.opcode));
      Machine machine({test.opcode, 0x80});
      machine.cpu.Q = test.q;
      machine.cpu.D = test.zero ? 0 : 1;
      machine.cpu.DF = test.carry;
      if (test.flag >= 0) {
        machine.bus.flags[static_cast<std::size_t>(test.flag)] = true;
      }
      CHECK(machine.run() == 2);
      CHECK(machine.cpu.pc() == (test.taken ? 0x80 : 2));
    }
  }
  SECTION("long branches and skips take three cycles") {
    struct Long {
      std::uint8_t opcode;
      bool q, zero, carry, interrupts;
      std::uint16_t pc;
    };
    static constexpr Long kLong[] = {
        {0xC0, false, false, false, true, 0x5678}, {0xC1, true, false, false, true, 0x5678},
        {0xC1, false, false, false, true, 3},      {0xC2, false, true, false, true, 0x5678},
        {0xC3, false, false, true, true, 0x5678},  {0xC4, true, true, true, true, 1},
        {0xC5, false, false, false, true, 3},      {0xC5, true, false, false, true, 1},
        {0xC6, false, false, false, true, 3},      {0xC7, false, false, false, true, 3},
        {0xC7, false, false, true, true, 1},       {0xC8, true, true, true, true, 3},
        {0xC9, false, false, false, true, 0x5678}, {0xCA, false, false, false, true, 0x5678},
        {0xCA, false, true, false, true, 3},       {0xCB, false, false, false, true, 0x5678},
        {0xCC, false, false, false, true, 3},      {0xCC, false, false, false, false, 1},
        {0xCD, true, false, false, true, 3},       {0xCE, false, true, false, true, 3},
        {0xCF, false, false, true, true, 3},       {0xCF, false, false, false, true, 1},
    };
    for (const Long& test : kLong) {
      INFO("opcode " << static_cast<int>(test.opcode));
      Machine machine({test.opcode, 0x56, 0x78});
      machine.cpu.Q = test.q;
      machine.cpu.D = test.zero ? 0 : 1;
      machine.cpu.DF = test.carry;
      machine.cpu.IE = test.interrupts;
      CHECK(machine.run() == 3);
      CHECK(machine.cpu.pc() == test.pc);
    }
  }
}

TEST_CASE("CDP1802 input, output and Q", "[cdp1802]") {
  Machine machine({0x63, 0x6B, 0x7B, 0x7A});
  machine.cpu.X = 4;
  machine.cpu.R[4] = 0x2000;
  machine.bus.memory[0x2000] = 0x5A;
  machine.bus.inputs[3] = 0xC3;
  std::uint16_t address_at_output = 0;
  machine.bus.on_output = [&] { address_at_output = machine.cpu.R[4]; };
  machine.run();                      // OUT 3
  CHECK(address_at_output == 0x2000); // the address is on the bus with the byte
  REQUIRE(machine.bus.outputs.size() == 1);
  CHECK(machine.bus.outputs[0] == std::pair<int, std::uint8_t>{3, 0x5A});
  CHECK(machine.cpu.R[4] == 0x2001);
  machine.run(); // INP 3 goes to D and to memory
  CHECK(machine.cpu.D == 0xC3);
  CHECK(machine.bus.memory[0x2001] == 0xC3);
  CHECK(machine.cpu.R[4] == 0x2001);
  machine.run();
  CHECK(machine.bus.q);
  machine.run();
  CHECK_FALSE(machine.bus.q);
}

TEST_CASE("CDP1802 DMA and interrupts come between instructions, DMA first", "[cdp1802]") {
  using enum Cdp1802State;
  Machine machine({0xC4, 0xC4});
  machine.cpu.R[1] = 0x0300;
  machine.bus.memory[0x0100] = 0x11;
  machine.bus.memory[0x0101] = 0x22;
  machine.cpu.P = 3; // R(0) is the DMA pointer
  machine.cpu.X = 5;
  machine.cpu.R[3] = 0;
  machine.cpu.R[0] = 0x0100;
  machine.cpu.cycle(); // the fetch: a request that comes during the instruction waits for its end
  machine.bus.dma_out_left = 2;
  machine.bus.interrupt = true;
  for (int cycle = 0; cycle < 6; ++cycle) {
    machine.cpu.cycle();
  }
  CHECK(machine.bus.states == std::vector<Cdp1802State>{Fetch, Execute, Execute, Dma, Dma, Interrupt, Fetch});
  CHECK(machine.bus.displayed == std::vector<std::uint8_t>{0x11, 0x22});
  CHECK(machine.cpu.R[0] == 0x0102);
  CHECK(machine.cpu.T == 0x53);
  CHECK(machine.cpu.P == 1);
  CHECK(machine.cpu.X == 2);
  CHECK_FALSE(machine.cpu.IE);
  CHECK(machine.cpu.instruction_address() == 0x0300);
  CHECK(machine.bus.interrupts_started == 1);
}

TEST_CASE("CDP1802 IDL waits for a DMA or an interrupt", "[cdp1802]") {
  Machine machine({0x00, 0x17});
  machine.cpu.P = 3;
  machine.cpu.R[3] = 0;
  machine.cpu.R[0] = 0x0100;
  for (int cycle = 0; cycle < 20; ++cycle) {
    machine.cpu.cycle();
  }
  CHECK(machine.cpu.pc() == 1);
  CHECK(machine.bus.states.back() == Cdp1802State::Execute);
  machine.bus.dma_out_left = 1;
  machine.cpu.cycle(); // the last idle cycle sees it
  machine.cpu.cycle();
  CHECK(machine.bus.states.back() == Cdp1802State::Dma);
  machine.run();
  CHECK(machine.cpu.R[7] == 1);
}

TEST_CASE("CDP1802 LOAD puts bytes into memory through R(0), and RESET starts them", "[cdp1802]") {
  Bus bus;
  Cdp1802<Bus> cpu(bus);
  cpu.power_on();
  cpu.set_mode(Cdp1802Mode::Load);
  for (int cycle = 0; cycle < 4; ++cycle) {
    cpu.cycle();
  }
  for (const std::uint8_t byte : std::array<std::uint8_t, 3>{0x7B, 0x30, 0x01}) {
    bus.switches = byte;
    bus.dma_in_left = 1;
    for (int cycle = 0; cycle < 4; ++cycle) {
      cpu.cycle();
    }
  }
  CHECK(bus.memory[0] == 0x7B);
  CHECK(bus.memory[1] == 0x30);
  CHECK(bus.memory[2] == 0x01);
  CHECK(cpu.R[0] == 3);
  CHECK_FALSE(bus.q);
  cpu.set_mode(Cdp1802Mode::Reset);
  cpu.cycle();
  cpu.set_mode(Cdp1802Mode::Run);
  for (int cycle = 0; cycle < 3; ++cycle) {
    cpu.cycle();
  }
  CHECK(bus.q);
  cpu.set_mode(Cdp1802Mode::Reset);
  CHECK_FALSE(bus.q);
}

TEST_CASE("CDP1802 states round-trip in the middle of an instruction", "[cdp1802]") {
  Machine machine({0xC0, 0x12, 0x34});
  machine.cpu.cycle();
  machine.cpu.cycle();
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  machine.cpu.sync_state(writer);
  Machine other({0xC0, 0x12, 0x34});
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.cpu.sync_state(reader);
  reader.finish();
  other.cpu.cycle();
  CHECK(other.cpu.pc() == 0x1234);
}

TEST_CASE("CDP1802 disassembler", "[cdp1802]") {
  const auto text = [](std::initializer_list<std::uint8_t> bytes, int length) {
    std::vector<std::uint8_t> memory(0x200, 0);
    std::size_t at = 0xFF;
    for (const std::uint8_t byte : bytes) {
      memory[at++] = byte;
    }
    const auto result =
        vitrine::devices::disassemble_cdp1802(0xFF, [&](std::uint16_t address) { return memory[address]; });
    CHECK(result.length == length);
    return result.text;
  };
  CHECK(text({0x00}, 1) == "IDL");
  CHECK(text({0x0A}, 1) == "LDN RA");
  CHECK(text({0x3A, 0x42}, 2) == "BNZ 0142h");
  CHECK(text({0x38, 0x42}, 1) == "SKP");
  CHECK(text({0x61}, 1) == "OUT 1");
  CHECK(text({0x6E}, 1) == "INP 6");
  CHECK(text({0x60}, 1) == "IRX");
  CHECK(text({0x68}, 1) == "DB 68h");
  CHECK(text({0x7C, 0x10}, 2) == "ADCI 10h");
  CHECK(text({0x7E}, 1) == "SHLC");
  CHECK(text({0xC0, 0x12, 0x34}, 3) == "LBR 1234h");
  CHECK(text({0xC8}, 1) == "LSKP");
  CHECK(text({0xD3}, 1) == "SEP R3");
  CHECK(text({0xF8, 0xFF}, 2) == "LDI FFh");
  CHECK(text({0xFE}, 1) == "SHL");
}
