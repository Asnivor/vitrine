// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/i8080/i8080_disassembler.h"
#include "devices/cpu/i8080/i8085.h"
#include "emu/state_archive.h"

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

namespace {

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  bool serial_in = false;
  bool serial_out = false;
  bool finished = false;

  std::uint8_t fetch(std::uint16_t address) { return memory[address]; }
  std::uint8_t read(std::uint16_t address) { return memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) { memory[address] = value; }
  std::uint8_t input(std::uint8_t) { return 0; }
  void output(std::uint8_t, std::uint8_t) { finished = true; }
  void instruction_start(std::uint16_t, bool) {}
};

struct Link {
  Bus& bus;
  std::uint8_t fetch(std::uint16_t address) { return bus.fetch(address); }
  std::uint8_t read(std::uint16_t address) { return bus.read(address); }
  void write(std::uint16_t address, std::uint8_t value) { bus.write(address, value); }
  std::uint8_t input(std::uint8_t port) { return bus.input(port); }
  void output(std::uint8_t port, std::uint8_t value) { bus.output(port, value); }
  void instruction_start(std::uint16_t, bool) {}
  bool serial_in() { return bus.serial_in; }
  void serial_out(bool level) { bus.serial_out = level; }
};

struct Machine {
  Bus bus;
  Link link{bus};
  vitrine::devices::I8085<Link> cpu{link};

  explicit Machine(std::initializer_list<std::uint8_t> code, std::uint16_t at = 0x100) {
    std::copy(code.begin(), code.end(), bus.memory.begin() + at);
    cpu.PC = at;
    cpu.SP = 0x8000;
  }
  std::uint32_t run(int instructions) {
    std::uint32_t spent = 0;
    for (int index = 0; index < instructions; ++index) {
      spent += cpu.step();
    }
    return spent;
  }
};

constexpr std::uint8_t kEi = 0xFB;
constexpr std::uint8_t kSim = 0x30;
constexpr std::uint8_t kRim = 0x20;

// The CP/M programs that test an 8080: see i8080_tests.cpp.
std::string run_exerciser(const std::string& name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/radio86rk/cpu_tests" / name;
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    SKIP("Missing local file " + path.string());
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  Machine machine({});
  auto& memory = machine.bus.memory;
  std::copy(image.begin(), image.end(), memory.begin() + 0x100);
  memory[0] = 0xD3; // OUT: the end
  memory[5] = 0xC9; // RET: CP/M's call
  std::string output;
  while (!machine.bus.finished) {
    if (machine.cpu.PC == 5) {
      if (machine.cpu.C == 2) {
        output += static_cast<char>(machine.cpu.E);
      } else if (machine.cpu.C == 9) {
        for (std::uint16_t at = machine.cpu.de(); memory[at] != '$'; ++at) {
          output += static_cast<char>(memory[at]);
        }
      }
    }
    machine.cpu.step();
  }
  return output;
}

} // namespace

TEST_CASE("8085: the 8080's own test programs pass (local)", "[i8085][local]") {
  const std::string first = run_exerciser("TST8080.COM");
  INFO(first);
  CHECK(first.find("CPU IS OPERATIONAL") != std::string::npos);
  const std::string second = run_exerciser("CPUTEST.COM");
  INFO(second);
  // This one knows an 8080: it stops at the flags' bit 1, which is always set there and is an 8085's V.
  CHECK(second.find("CPU IS 8080/8085") != std::string::npos);
  CHECK(second.find("REGISTER f CONTAINS 00H") != std::string::npos);
  CHECK(second.find("BUT SHOULD CONTAIN 02H") != std::string::npos);
}

TEST_CASE("8085: its T-states differ from the 8080's", "[i8085]") {
  CHECK(Machine({0x41}).run(1) == 4);                   // MOV B,C
  CHECK(Machine({0x03}).run(1) == 6);                   // INX B
  CHECK(Machine({0xCD, 0x00, 0x20}).run(1) == 18);      // CALL
  CHECK(Machine({0xC4, 0x00, 0x20}).run(1) == 18);      // CNZ, taken
  CHECK(Machine({0xCC, 0x00, 0x20}).run(1) == 9);       // CZ, not
  CHECK(Machine({0xC2, 0x00, 0x20}).run(1) == 10);      // JNZ, taken
  CHECK(Machine({0xCA, 0x00, 0x20}).run(1) == 7);       // JZ, not
  CHECK(Machine({0xC0}).run(1) == 12);                  // RNZ, taken
  CHECK(Machine({0xC8}).run(1) == 6);                   // RZ, not
  CHECK(Machine({0xE3}).run(1) == 16);                  // XTHL
  CHECK(Machine({0xC5}).run(1) == 12);                  // PUSH B
}

TEST_CASE("8085: SIM's masks let its interrupts through, the edge of RST 7.5 kept", "[i8085]") {
  // MVI A,0B (mask 7.5 off, 6.5 and 5.5 on); SIM; EI; NOP; NOP
  Machine machine({0x3E, 0x0B, kSim, kEi, 0x00, 0x00});
  machine.cpu.set_rst65(true);
  machine.cpu.set_rst75(true);
  machine.cpu.set_rst75(false);
  machine.run(4); // to the instruction after EI, which is run first
  CHECK(machine.cpu.PC == 0x105);
  CHECK(machine.run(1) == 12);
  CHECK(machine.cpu.PC == 0x3C);
  CHECK_FALSE(machine.cpu.IFF);
  CHECK(machine.bus.memory[0x7FFE] == 0x05);
  CHECK(machine.bus.memory[0x7FFF] == 0x01);
  machine.cpu.IFF = true;
  machine.run(1);
  CHECK(machine.cpu.PC == 0x3D); // the edge is spent, RST 6.5 masked
}

TEST_CASE("8085: RST 6.5 comes before RST 5.5, and both before INTR", "[i8085]") {
  Machine machine({0x3E, 0x08, kSim, kEi, 0x00});
  machine.cpu.set_rst65(true);
  machine.cpu.set_rst55(true);
  machine.cpu.set_interrupt(true, 0xCF);
  machine.run(5);
  CHECK(machine.cpu.PC == 0x34);
  machine.cpu.set_rst65(false);
  machine.cpu.IFF = true;
  machine.run(1);
  CHECK(machine.cpu.PC == 0x2C);
  machine.cpu.set_rst55(false);
  machine.cpu.IFF = true;
  machine.run(1);
  CHECK(machine.cpu.PC == 0x08);
}

TEST_CASE("8085: TRAP is never masked, and RIM then tells what EI had been", "[i8085]") {
  Machine machine({kEi, 0x76});
  machine.bus.memory[0x24] = kRim;
  machine.bus.memory[0x25] = kRim;
  machine.bus.serial_in = true;
  machine.run(3);
  CHECK(machine.cpu.Halted);
  machine.cpu.set_trap(true);
  machine.run(1);
  CHECK(machine.cpu.PC == 0x24);
  CHECK_FALSE(machine.cpu.Halted);
  machine.run(1);
  CHECK(machine.cpu.A == 0x8F); // SID, enabled before, all masked
  machine.run(1);
  CHECK(machine.cpu.A == 0x87);
}

TEST_CASE("8085: SIM drives SOD only when asked", "[i8085]") {
  Machine machine({0x3E, 0xC0, kSim, 0x3E, 0x00, kSim, 0x3E, 0x40, kSim});
  machine.run(2);
  CHECK(machine.bus.serial_out);
  machine.run(2);
  CHECK(machine.bus.serial_out);
  machine.run(2);
  CHECK_FALSE(machine.bus.serial_out);
}

TEST_CASE("8085: the undocumented instructions", "[i8085]") {
  SECTION("DSUB") {
    Machine machine({0x08});
    machine.cpu.set_hl(0x1234);
    machine.cpu.set_bc(0x1235);
    CHECK(machine.run(1) == 10);
    CHECK(machine.cpu.hl() == 0xFFFF);
    CHECK(machine.cpu.CF);
    CHECK_FALSE(machine.cpu.ZF);
    CHECK(machine.cpu.KF);
  }
  SECTION("ARHL and RDEL") {
    Machine machine({0x10, 0x18});
    machine.cpu.set_hl(0x8003);
    machine.cpu.set_de(0x4000);
    machine.run(1);
    CHECK(machine.cpu.hl() == 0xC001);
    CHECK(machine.cpu.CF);
    machine.run(1);
    CHECK(machine.cpu.de() == 0x8001);
    CHECK_FALSE(machine.cpu.CF);
    CHECK(machine.cpu.VF);
  }
  SECTION("LDHI, LDSI, SHLX and LHLX") {
    Machine machine({0x28, 0x10, 0xD9, 0x21, 0x00, 0x00, 0xED, 0x38, 0x02});
    machine.cpu.set_hl(0x4000);
    machine.run(2);
    CHECK(machine.cpu.de() == 0x4010);
    CHECK(machine.bus.memory[0x4011] == 0x40);
    machine.run(2);
    CHECK(machine.cpu.hl() == 0x4000);
    machine.run(1);
    CHECK(machine.cpu.de() == 0x8002);
  }
  SECTION("JK after DCX counts to nothing, and RSTV") {
    Machine machine({0x0B, 0xDD, 0x00, 0x01, 0x3E, 0x7F, 0x3C, 0xCB}); // DCX B; JNK 0100; MVI A,7F; INR A; RSTV
    machine.cpu.set_bc(2);
    machine.run(6);
    CHECK(machine.cpu.bc() == 0xFFFF);
    CHECK(machine.cpu.PC == 0x104);
    machine.run(3);
    CHECK(machine.cpu.PC == 0x40);
  }
}

TEST_CASE("8085: a compare sets K to the signed result", "[i8085]") {
  Machine machine({0xFE, 0x01, 0xFE, 0x7F});
  machine.cpu.A = 0x80; // -128, less than 1 though the difference is positive
  machine.run(1);
  CHECK(machine.cpu.VF);
  CHECK_FALSE(machine.cpu.SF);
  CHECK(machine.cpu.KF);
}

TEST_CASE("8085: the state comes back", "[i8085]") {
  Machine machine({0x3E, 0x0D, kSim, kEi});
  machine.cpu.set_psw(0xF7);
  machine.cpu.set_rst75(true);
  machine.run(3);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  machine.cpu.sync_state(writer);
  Machine other({});
  auto reader = vitrine::emu::StateArchive::reader(state);
  other.cpu.sync_state(reader);
  CHECK(other.cpu.psw() == machine.cpu.psw());
  CHECK(other.cpu.PC == machine.cpu.PC);
  CHECK(other.cpu.A == 0x0D);
  other.bus.memory[machine.cpu.PC] = 0;
  other.run(2);
  CHECK(other.cpu.PC == machine.cpu.PC + 2); // RST 7.5 is still masked
}

TEST_CASE("8085: the disassembler knows its own instructions", "[i8085]") {
  const std::vector<std::uint8_t> code = {0xFD, 0x34, 0x12, 0x28, 0x05, 0x20, 0x41};
  const auto at = [&](std::uint16_t address) {
    return vitrine::devices::disassemble_i8085(address, [&](std::uint16_t where) { return code[where]; });
  };
  CHECK(at(0).text == "JK 1234h");
  CHECK(at(0).length == 3);
  CHECK(at(3).text == "LDHI 05h");
  CHECK(at(5).text == "RIM");
  CHECK(at(6).text == "MOV B, C");
}

TEST_CASE("8085: an 8259's CALL, once the instruction after EI has run", "[i8085]") {
  Machine machine({0xFB, 0x00, 0x00}); // EI; NOP; NOP
  machine.run(1);
  CHECK_FALSE(machine.cpu.accepts_interrupt());
  machine.run(1);
  REQUIRE(machine.cpu.accepts_interrupt());
  const std::uint64_t before = machine.cpu.cycles;
  CHECK(machine.cpu.call_interrupt(0x1234) == 18);
  CHECK(machine.cpu.cycles == before + 18);
  CHECK(machine.cpu.PC == 0x1234);
  CHECK(machine.cpu.SP == 0x7FFE);
  CHECK(machine.bus.memory[0x7FFE] == 0x02);
  CHECK_FALSE(machine.cpu.accepts_interrupt());
}
