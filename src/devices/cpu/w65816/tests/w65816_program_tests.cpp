// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the SingleStepTests set doesn't reach: the reset and interrupt sequences, when an interrupt is taken, WAI, STP,
// ABORT, states and the disassembler.

#include "devices/cpu/w65816/w65816.h"
#include "devices/cpu/w65816/w65816_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

namespace {

using vitrine::devices::disassemble_w65816;
using vitrine::devices::W65816;
using vitrine::devices::W65816Read;

struct Machine {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x1000000);
  std::vector<std::uint32_t> vector_reads;
  std::vector<std::uint32_t> writes;
  std::function<void(std::uint32_t)> on_cycle; // called with each cycle's address
  W65816<Machine> cpu{*this};

  Machine() {
    set_vector(0xFFFC, 0x1000);
    set_vector(0xFFFE, 0x2000); // emulation IRQ
    set_vector(0xFFFA, 0x2100); // emulation NMI
    set_vector(0xFFF8, 0x2200); // emulation ABORT
    set_vector(0xFFEE, 0x3000); // native IRQ
    set_vector(0xFFEA, 0x3100); // native NMI
    set_vector(0xFFE8, 0x3200); // native ABORT
  }
  void set_vector(std::uint32_t at, std::uint16_t target) {
    memory[at] = static_cast<std::uint8_t>(target);
    memory[at + 1] = static_cast<std::uint8_t>(target >> 8);
  }
  void program(std::uint32_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  void cycle(std::uint32_t address) {
    if (on_cycle) {
      on_cycle(address);
    }
  }
  std::uint8_t read(std::uint32_t address, W65816Read kind) {
    cycle(address);
    if (kind == W65816Read::Vector) {
      vector_reads.push_back(address);
    }
    return memory[address];
  }
  void write(std::uint32_t address, std::uint8_t value) {
    cycle(address);
    writes.push_back(address);
    memory[address] = value;
  }
  void internal(std::uint32_t address) { cycle(address); }
  std::uint64_t run() {
    const std::uint64_t before = cpu.cycles;
    cpu.execute();
    return cpu.cycles - before;
  }
};

} // namespace

TEST_CASE("W65816: reset takes seven cycles into emulation mode", "[w65816]") {
  Machine machine;
  CHECK(machine.run() == 7);
  CHECK(machine.cpu.pc == 0x1000);
  CHECK(machine.cpu.e);
  CHECK(machine.cpu.s == 0x01FC);
  CHECK((machine.cpu.p & 0x3C) == 0x34); // M, X and I set, D clear
  CHECK(machine.vector_reads == std::vector<std::uint32_t>{0xFFFC, 0xFFFD});
  CHECK(machine.writes.empty());
}

TEST_CASE("W65816: an IRQ in native mode pushes the program bank and takes eight cycles", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0x18, 0xFB, 0x58, 0xEA, 0xEA, 0xEA}); // CLC : XCE : CLI : NOP...
  machine.program(0x3000, {0x40});                               // RTI
  for (int i = 0; i < 3; ++i) {
    machine.run();
  }
  machine.cpu.set_irq(true);
  CHECK(machine.run() == 2); // CLI: I is still set as its last cycle starts
  CHECK(machine.run() == 2); // so one more instruction runs
  CHECK(machine.cpu.interrupt_due());
  CHECK(machine.run() == 8);
  CHECK(machine.cpu.pc == 0x3000);
  CHECK(machine.writes.size() == 4);
  machine.cpu.set_irq(false);
  CHECK(machine.run() == 7); // RTI with the bank
  CHECK(machine.cpu.pc == 0x1004);
  CHECK((machine.cpu.p & 0x04) == 0);
}

TEST_CASE("W65816: an IRQ in emulation mode takes seven cycles and pushes B clear", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0x58, 0xEA, 0xEA});
  machine.run();
  machine.run();
  machine.cpu.set_irq(true);
  machine.run();
  CHECK(machine.run() == 7);
  CHECK(machine.cpu.pc == 0x2000);
  CHECK((machine.memory[machine.cpu.s + 1U] & 0x10) == 0);
}

TEST_CASE("W65816: an interrupt line that rises in an instruction's last cycle waits for the next", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0x58, 0xAD, 0x00, 0x50, 0xEA, 0xEA}); // CLI : LDA $5000 : NOP
  machine.run();
  machine.run();
  machine.on_cycle = [&](std::uint32_t address) {
    if (address == 0x5000) { // LDA's last cycle
      machine.cpu.set_irq(true);
    }
  };
  machine.run();
  CHECK_FALSE(machine.cpu.interrupt_due());
  machine.run();
  CHECK(machine.cpu.interrupt_due());
}

TEST_CASE("W65816: an NMI is an edge, taken once", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0xEA, 0xEA});
  machine.program(0x2100, {0xEA, 0xEA});
  machine.run();
  machine.cpu.set_nmi(true);
  machine.run();
  machine.run();
  CHECK(machine.cpu.pc == 0x2100);
  machine.run();
  CHECK(machine.cpu.pc == 0x2101);
  CHECK_FALSE(machine.cpu.interrupt_due());
}

TEST_CASE("W65816: WAI ends on a masked IRQ without taking it, STP only on reset", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0xCB, 0xEA, 0xDB}); // WAI : NOP : STP, with I set
  machine.run();
  machine.run();
  for (int i = 0; i < 5; ++i) {
    CHECK(machine.run() == 1);
    CHECK(machine.cpu.waiting());
  }
  machine.cpu.set_irq(true);
  machine.run();
  CHECK_FALSE(machine.cpu.waiting());
  CHECK(machine.run() == 2);
  CHECK(machine.cpu.pc == 0x1002);
  CHECK(machine.run() == 3);
  machine.cpu.set_nmi(true);
  machine.run();
  CHECK(machine.cpu.stopped());
  machine.cpu.reset();
  machine.run();
  CHECK(machine.cpu.pc == 0x1000);
  CHECK_FALSE(machine.cpu.stopped());
}

TEST_CASE("W65816: ABORT leaves the registers and returns to the aborted instruction", "[w65816]") {
  Machine machine;
  machine.program(0x1000, {0x18, 0xFB, 0xC2, 0x30, 0xAF, 0x00, 0x00, 0x12}); // ... REP #$30 : LDA $120000
  machine.program(0x3200, {0x40});                                           // RTI
  machine.memory[0x120000] = 0x34;
  for (int i = 0; i < 4; ++i) {
    machine.run();
  }
  machine.on_cycle = [&](std::uint32_t address) {
    if (address == 0x120000) {
      machine.cpu.abort();
    }
  };
  CHECK(machine.run() == 6); // the instruction still runs to its end
  CHECK(machine.cpu.a == 0);
  machine.on_cycle = nullptr;
  CHECK(machine.run() == 8);
  CHECK(machine.cpu.pc == 0x3200);
  machine.run();
  CHECK(machine.cpu.pc == 0x1004);
  machine.run();
  CHECK(machine.cpu.a == 0x0034);
}

TEST_CASE("W65816: MVN moves C + 1 bytes at seven cycles each and can be interrupted between them", "[w65816]") {
  Machine machine;
  // CLC : XCE : REP #$30 : CLI : LDX #$2000 : LDY #$4000 : LDA #$0003 : MVN $01,$02 : NOP
  machine.program(0x1000, {0x18, 0xFB, 0xC2, 0x30, 0x58, 0xA2, 0x00, 0x20, 0xA0, 0x00, 0x40, 0xA9, 0x03, 0x00, 0x54,
                           0x02, 0x01, 0xEA});
  machine.program(0x3000, {0x40});
  machine.program(0x012000, {1, 2, 3, 4});
  for (int i = 0; i < 8; ++i) {
    machine.run();
  }
  CHECK(machine.run() == 7);
  machine.cpu.set_irq(true);
  CHECK(machine.run() == 7);
  machine.cpu.set_irq(false);
  CHECK(machine.run() == 8); // the interrupt, with the move half done
  CHECK(machine.cpu.pc == 0x3000);
  machine.run();
  machine.run();
  machine.run();
  CHECK(machine.cpu.pc == 0x1011);
  CHECK(machine.cpu.a == 0xFFFF);
  CHECK(machine.cpu.dbr == 0x02);
  CHECK(machine.memory[0x024000] == 1);
  CHECK(machine.memory[0x024003] == 4);
  CHECK(machine.memory[0x024004] == 0);
}

TEST_CASE("W65816: a state replays exactly", "[w65816]") {
  Machine machine;
  // CLC : XCE : REP #$30 : SED : ADC #$1999 : PHA : PLA : BRA -7
  machine.program(0x1000, {0x18, 0xFB, 0xC2, 0x30, 0xF8, 0x69, 0x99, 0x19, 0x48, 0x68, 0x80, 0xF9});
  for (int i = 0; i < 20; ++i) {
    machine.run();
  }
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  machine.cpu.sync_state(writer);
  for (int i = 0; i < 50; ++i) {
    machine.run();
  }
  const auto a = machine.cpu.a;
  const auto cycles = machine.cpu.cycles;
  auto reader = vitrine::emu::StateArchive::reader(state);
  machine.cpu.sync_state(reader);
  for (int i = 0; i < 50; ++i) {
    machine.run();
  }
  CHECK(machine.cpu.a == a);
  CHECK(machine.cpu.cycles == cycles);
}

TEST_CASE("W65816: the disassembler", "[w65816]") {
  std::vector<std::uint8_t> memory(0x1000000);
  const auto listing = [&](std::initializer_list<int> bytes, bool memory8 = true, bool index8 = true) {
    std::uint32_t at = 0x021000;
    for (const int byte : bytes) {
      memory[at++] = static_cast<std::uint8_t>(byte);
    }
    const auto result =
        disassemble_w65816(0x021000, [&](std::uint32_t address) { return memory[address]; }, memory8, index8);
    CHECK(result.length == static_cast<int>(bytes.size()));
    return result.text;
  };
  CHECK(listing({0xA9, 0x12}) == "LDA #$12");
  CHECK(listing({0xA9, 0x12, 0x34}, false) == "LDA #$3412");
  CHECK(listing({0xA2, 0x12, 0x34}, true, false) == "LDX #$3412");
  CHECK(listing({0x22, 0xA8, 0x00, 0xE1}) == "JSL $E100A8");
  CHECK(listing({0xBF, 0x00, 0x20, 0xE1}) == "LDA $E12000,X");
  CHECK(listing({0xB7, 0x10}) == "LDA [$10],Y");
  CHECK(listing({0x93, 0x05}) == "STA ($05,S),Y");
  CHECK(listing({0x54, 0x02, 0x01}) == "MVN $01,$02");
  CHECK(listing({0x80, 0xFE}) == "BRA $1000");
  CHECK(listing({0x82, 0xFD, 0xFF}) == "BRL $1000");
  CHECK(listing({0xDC, 0x34, 0x12}) == "JML [$1234]");
  CHECK(listing({0xFC, 0x34, 0x12}) == "JSR ($1234,X)");
  CHECK(listing({0xFB}) == "XCE");
  CHECK(listing({0x0A}) == "ASL A");
}
