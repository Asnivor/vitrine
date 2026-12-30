// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/csg4510/csg4510.h"
#include "devices/cpu/csg4510/csg4510_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

// 64K of RAM, a cycle counted for every access.
struct Board {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x10000, 0xEA);
  devices::Csg4510<Board> cpu{*this};
  int cycles = 0;
  int instructions = 0;
  int interrupts = 0;
  bool slow = false;

  std::uint8_t cpu_read(std::uint16_t address, bool) {
    ++cycles;
    return ram[address];
  }
  void cpu_write(std::uint16_t address, std::uint8_t value) {
    ++cycles;
    ram[address] = value;
  }
  void cpu_idle() { ++cycles; }
  [[nodiscard]] bool cpu_slow() const { return slow; }
  void cpu_map_changed() {}
  void cpu_instruction(std::uint16_t, bool interrupt) {
    ++instructions;
    interrupts += interrupt ? 1 : 0;
  }

  void put(std::uint16_t address, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      ram[address++] = static_cast<std::uint8_t>(byte);
    }
  }
  // A program at $2000, the reset over.
  void start(std::initializer_list<int> program) {
    put(0xFFFA, {0x00, 0x50, 0x00, 0x20, 0x00, 0x60});
    put(0x2000, program);
    cpu.reset();
    cpu.step();
    cycles = 0;
  }
  // The cycles of the next instruction.
  int step() {
    const int before = cycles;
    cpu.step();
    return cycles - before;
  }
};

} // namespace

TEST_CASE("4510: the reset and the stack pointer's two modes", "[c65][csg4510]") {
  Board board;
  board.start({0x03, 0xA2, 0x00, 0x9A, 0x48, 0x02, 0x48, 0x48});  // SEE, LDX #0, TXS, PHA, CLE, PHA, PHA
  CHECK(board.cpu.PC == 0x2000);
  CHECK((board.cpu.SP >> 8) == 0x01);
  CHECK(board.step() == 2);
  CHECK(board.step() == 2);
  CHECK(board.step() == 1);
  CHECK(board.step() == 3);
  CHECK(board.cpu.SP == 0x01FF);  // E set: the stack stays in its page
  CHECK(board.step() == 2);
  board.cpu.SP = 0x0100;
  board.step();
  CHECK(board.cpu.SP == 0x00FF);  // E clear: sixteen bits
}

TEST_CASE("4510: the cycles of the specification, and the 6502's at the C64's speed", "[c65][csg4510]") {
  struct Timing {
    std::vector<int> code;
    int fast, slow;
  };
  const std::vector<Timing> timings{
      {{0xE8}, 1, 2},              // INX
      {{0x58}, 2, 2},              // CLI
      {{0xA9, 1}, 2, 2},           // LDA #
      {{0xA5, 1}, 3, 3},           // LDA bp
      {{0xB5, 1}, 3, 4},           // LDA bp,X
      {{0xAD, 0, 0x30}, 4, 4},     // LDA abs
      {{0xBD, 0, 0x30}, 4, 4},     // LDA abs,X
      {{0xBD, 0xFF, 0x30}, 4, 5},  // ... over a page
      {{0x9D, 0, 0x30}, 4, 5},     // STA abs,X
      {{0xA1, 1}, 5, 6},           // LDA (bp,X)
      {{0xB1, 1}, 5, 5},           // LDA (bp),Y
      {{0x91, 1}, 5, 6},           // STA (bp),Y
      {{0xB2, 1}, 5, 5},           // LDA (bp),Z: not a 6502's
      {{0xE6, 1}, 4, 5},           // INC bp
      {{0xF6, 1}, 4, 6},           // INC bp,X
      {{0xEE, 0, 0x30}, 5, 6},     // INC abs
      {{0xFE, 0, 0x30}, 5, 7},     // INC abs,X
      {{0x48}, 3, 3},              // PHA
      {{0x68}, 3, 4},              // PLA
      {{0x28}, 3, 4},              // PLP
      {{0x20, 0, 0x30}, 5, 6},     // JSR
      {{0x22, 0, 0x30}, 7, 7},     // JSR (abs)
      {{0x60}, 4, 6},              // RTS
      {{0x62, 2}, 7, 7},           // RTN
      {{0x40}, 5, 6},              // RTI
      {{0x4C, 0, 0x30}, 3, 3},     // JMP
      {{0x6C, 0, 0x30}, 5, 5},     // JMP ()
      {{0x00, 0}, 7, 7},           // BRK
      {{0x80, 4}, 2, 2},           // BRA: not a 6502's
      {{0xB0, 4}, 2, 2},           // BCS, not taken
      {{0x90, 4}, 2, 3},           // BCC, taken
      {{0x90, 0x80}, 2, 4},        // ... to another page
      {{0x93, 4, 0}, 3, 3},        // BCC, a word
      {{0x63, 4, 0}, 5, 5},        // BSR
      {{0x44, 1}, 4, 4},           // ASR bp
      {{0x42}, 2, 2},              // NEG
      {{0xE3, 1}, 6, 6},           // INW
      {{0xCB, 0, 0x30}, 7, 7},     // ASW
      {{0xF4, 0, 0}, 5, 5},        // PHW #
      {{0xFC, 0, 0x30}, 7, 7},     // PHW abs
      {{0xE2, 1}, 6, 6},           // LDA (d,SP),Y
      {{0x07, 1}, 4, 4},           // RMB
  };
  for (const auto& timing : timings) {
    for (const bool slow : {false, true}) {
      Board board;
      board.start({});
      board.slow = slow;
      std::copy(timing.code.begin(), timing.code.end(), board.ram.begin() + 0x2000);
      board.put(0x0001, {0x00, 0x30, 0x30});
      board.cpu.X = 1;
      board.cpu.Y = 0;
      board.cpu.P &= static_cast<std::uint8_t>(~board.cpu.kCarry);
      INFO(devices::disassemble_csg4510(0x2000, [&](std::uint16_t a) { return board.ram[a]; }).text << (slow ? " slow" : ""));
      CHECK(board.step() == (slow ? timing.slow : timing.fast));
    }
  }
}

TEST_CASE("4510: the new registers, words and branches", "[c65][csg4510]") {
  Board board;
  board.start({
      0xA9, 0x12, 0x5B,        // LDA #$12, TAB
      0xA3, 0x02,              // LDZ #2
      0xB2, 0x10,              // LDA ($10),Z: the pointer at $1210
      0xE3, 0x20,              // INW $20
      0x93, 0xFD, 0x0F,        // BCC to $3008
  });
  board.put(0x1210, {0x00, 0x40, 0x00});
  board.put(0x4002, {0x99});
  board.put(0x1220, {0xFF, 0x7F});
  board.cpu.P &= static_cast<std::uint8_t>(~board.cpu.kCarry);
  for (int i = 0; i < 4; ++i) {
    board.step();
  }
  CHECK(board.cpu.A == 0x99);
  board.step();
  CHECK(board.ram[0x1220] == 0x00);
  CHECK(board.ram[0x1221] == 0x80);
  CHECK((board.cpu.P & board.cpu.kNegative) != 0);
  board.step();
  CHECK(board.cpu.PC == 0x3008);  // $2009 + 2 + $0FFD

  // RTN drops what the caller pushed before the call
  board.put(0x3008, {0xF4, 0x34, 0x12, 0x20, 0x00, 0x70});  // PHW #$1234, JSR $7000
  board.put(0x7000, {0x62, 0x02});
  const auto stack = board.cpu.SP;
  board.step();
  CHECK(board.ram[stack] == 0x34);
  CHECK(board.ram[stack - 1] == 0x12);
  board.step();
  board.step();
  CHECK(board.cpu.PC == 0x300E);
  CHECK(board.cpu.SP == stack);
}

TEST_CASE("4510: decimal arithmetic", "[c65][csg4510]") {
  Board board;
  board.start({0xF8, 0x18, 0xA9, 0x58, 0x69, 0x46, 0x38, 0xE9, 0x05});  // SED, CLC, 58 + 46, SEC, - 05
  for (int i = 0; i < 4; ++i) {
    board.step();
  }
  CHECK(board.cpu.A == 0x04);
  CHECK((board.cpu.P & board.cpu.kCarry) != 0);
  board.step();
  board.step();
  CHECK(board.cpu.A == 0x99);
  CHECK((board.cpu.P & board.cpu.kCarry) == 0);
}

TEST_CASE("4510: interrupts wait for one-cycle instructions and for EOM", "[c65][csg4510]") {
  Board board;
  // CLI, INX, INX, LDA #0, then MAP, LDA #0, EOM, LDA #0
  board.start({0x58, 0xE8, 0xE8, 0xA9, 0x00});
  board.put(0x6000, {0x40});  // RTI
  board.step();
  board.cpu.set_irq(true);
  board.step();
  CHECK(board.interrupts == 0);
  board.step();
  board.step();
  CHECK(board.interrupts == 0);  // two INX: the interrupt has to wait for LDA to end
  CHECK(board.cpu.A == 0x00);
  board.step();
  CHECK(board.interrupts == 1);
  board.cpu.set_irq(false);

  board.start({0x58, 0x5C, 0xA9, 0x00, 0xEA, 0xA9, 0x00, 0xA9, 0x00});
  board.interrupts = 0;
  board.step();
  board.step();
  CHECK(board.cpu.interrupts_inhibited());
  board.cpu.nmi_edge();
  board.step();
  board.step();
  CHECK_FALSE(board.cpu.interrupts_inhibited());
  board.step();
  CHECK(board.interrupts == 0);
  board.step();
  CHECK(board.interrupts == 1);
  CHECK((board.cpu.PC & 0xFF00) == 0x5000);
}

TEST_CASE("4510: MAP's offsets and blocks", "[c65][csg4510]") {
  Board board;
  board.start({0x5C});
  board.cpu.A = 0x00;
  board.cpu.X = 0x21;  // blocks 1 (from $2000), offset $10000
  board.cpu.Y = 0x80;
  board.cpu.Z = 0x83;  // block 7, offset $38000
  board.step();
  CHECK_FALSE(board.cpu.mapped(0x1FFF));
  CHECK(board.cpu.mapped(0x2000));
  CHECK_FALSE(board.cpu.mapped(0xC000));
  CHECK(board.cpu.mapped(0xE000));
  CHECK(board.cpu.translate(0x2345) == 0x12345);
  CHECK(board.cpu.translate(0xE000) == 0x46000);
}

TEST_CASE("4510: the disassembler", "[c65][csg4510]") {
  const auto text = [](std::vector<std::uint8_t> code) {
    code.resize(4);
    const auto result = devices::disassemble_csg4510(0x2000, [&](std::uint16_t a) { return code[a - 0x2000u]; });
    return result.text + " " + std::to_string(result.length);
  };
  CHECK(text({0xB2, 0x12}) == "LDA ($12),Z 2");
  CHECK(text({0x5C}) == "MAP 1");
  CHECK(text({0x83, 0xFE, 0xFF}) == "BRA $2000 3");
  CHECK(text({0x8F, 0x10, 0xFD}) == "BBS0 $10,$2000 3");
  CHECK(text({0xF4, 0x34, 0x12}) == "PHW #$1234 3");
}

TEST_CASE("4510: reset preserves some registers and clears the map", "[c65][csg4510]") {
  Board board;
  board.start({0x5C, 0xEA}); // MAP, EOM
  board.cpu.A = 0x12;
  board.cpu.X = 0x21;
  board.cpu.Y = 0x80;
  board.cpu.Z = 0x83;
  board.cpu.B = 0x40;
  board.cpu.SP = 0x1234;
  board.cpu.P = 0xFF;
  board.cpu.nmi_edge();
  board.cpu.set_irq(true);
  board.step();
  CHECK(board.cpu.mapped(0x2000));
  board.cpu.reset();
  CHECK(board.cpu.B == 0);
  CHECK(board.cpu.Z == 0);
  CHECK(board.cpu.SP == 0x0134); // reset keeps the low byte of the stack pointer
  CHECK((board.cpu.P & board.cpu.kExtendDisable) != 0);
  CHECK((board.cpu.P & board.cpu.kInterrupt) != 0);
  CHECK((board.cpu.P & board.cpu.kBreak) != 0);
  CHECK((board.cpu.P & board.cpu.kDecimal) == 0);
  CHECK_FALSE(board.cpu.mapped(0x2000));
  CHECK_FALSE(board.cpu.interrupts_inhibited());
  CHECK(board.cpu.A == 0x12);
  CHECK(board.cpu.X == 0x21);
  CHECK(board.cpu.Y == 0x80);
  board.step();
  CHECK(board.cpu.PC == 0x2000); // the reset vector contains $2000
}

TEST_CASE("4510: INW and DEW wrap at the ends of a word", "[c65][csg4510]") {
  Board board;
  board.start({0xE3, 0x20, 0xC3, 0x22}); // INW $20, DEW $22
  board.put(0x0020, {0xFF, 0xFF});
  board.put(0x0022, {0x00, 0x00});

  board.step();
  CHECK(board.ram[0x0020] == 0x00);
  CHECK(board.ram[0x0021] == 0x00);
  CHECK((board.cpu.P & board.cpu.kZero) != 0);
  CHECK((board.cpu.P & board.cpu.kNegative) == 0);

  board.step();
  CHECK(board.ram[0x0022] == 0xFF);
  CHECK(board.ram[0x0023] == 0xFF);
  CHECK((board.cpu.P & board.cpu.kZero) == 0);
  CHECK((board.cpu.P & board.cpu.kNegative) != 0);
}

TEST_CASE("4510: ASW and ROW set carry, zero and negative by the word", "[c65][csg4510]") {
  Board board;
  board.start({0xCB, 0x20, 0x00, 0xEB, 0x22, 0x00}); // ASW $0020, ROW $0022
  board.put(0x0020, {0x01, 0x40});
  board.put(0x0022, {0x00, 0x80});

  board.step();
  CHECK(board.ram[0x0020] == 0x02);
  CHECK(board.ram[0x0021] == 0x80);
  CHECK((board.cpu.P & board.cpu.kCarry) == 0); // $4001's high bit was clear
  CHECK((board.cpu.P & board.cpu.kNegative) != 0);
  CHECK((board.cpu.P & board.cpu.kZero) == 0);

  board.step();
  CHECK(board.ram[0x0022] == 0x00);
  CHECK(board.ram[0x0023] == 0x00);
  CHECK((board.cpu.P & board.cpu.kCarry) != 0); // $8000 had the high bit set
  CHECK((board.cpu.P & board.cpu.kNegative) == 0);
  CHECK((board.cpu.P & board.cpu.kZero) != 0);
}

TEST_CASE("4510: a savestate restores an operation between MAP and EOM", "[c65][csg4510]") {
  Board board;
  board.start({0x5C, 0xEA}); // MAP, EOM
  board.cpu.A = 0;
  board.cpu.X = 0x21;
  board.cpu.Y = 0x80;
  board.cpu.Z = 0x83;
  board.step();
  CHECK(board.cpu.interrupts_inhibited());

  std::vector<std::byte> state;
  vitrine::emu::StateArchive writer = vitrine::emu::StateArchive::writer(state);
  board.cpu.sync_state(writer);

  Board other;
  other.start({0xEA});
  other.ram = board.ram;
  vitrine::emu::StateArchive reader = vitrine::emu::StateArchive::reader(state);
  other.cpu.sync_state(reader);

  board.step();
  other.step();
  CHECK_FALSE(board.cpu.interrupts_inhibited());
  CHECK_FALSE(other.cpu.interrupts_inhibited());
  CHECK(other.cpu.PC == board.cpu.PC);
  CHECK(other.cpu.A == board.cpu.A);
  CHECK(other.cpu.X == board.cpu.X);
  CHECK(other.cpu.Y == board.cpu.Y);
  CHECK(other.cpu.Z == board.cpu.Z);
}
