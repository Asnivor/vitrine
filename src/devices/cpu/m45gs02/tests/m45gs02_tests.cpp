// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/m45gs02/m45gs02.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <initializer_list>
#include <map>
#include <vector>

namespace {

using namespace vitrine;

// 64K of RAM under the map, and a few bytes anywhere else in the 28 bits.
struct Board {
  std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x10000, 0xEA);
  std::map<std::uint32_t, std::uint8_t> far;
  devices::M45gs02<Board> cpu{*this};
  int cycles = 0;
  int interrupts = 0;
  int writes_to_d019 = 0;
  bool slow = false;

  std::uint8_t cpu_fetch(std::uint16_t address, bool) {
    ++cycles;
    return ram[address];
  }
  std::uint8_t cpu_read(std::uint16_t address) {
    ++cycles;
    return ram[address];
  }
  void cpu_write(std::uint16_t address, std::uint8_t value) {
    ++cycles;
    writes_to_d019 += address == 0xD019 ? 1 : 0;
    ram[address] = value;
  }
  std::uint8_t cpu_read_far(std::uint32_t address) {
    ++cycles;
    return address < ram.size() ? ram[address] : far[address];
  }
  void cpu_write_far(std::uint32_t address, std::uint8_t value) {
    ++cycles;
    if (address < ram.size()) {
      ram[address] = value;
    } else {
      far[address] = value;
    }
  }
  void cpu_idle() { ++cycles; }
  [[nodiscard]] bool cpu_slow() const { return slow; }
  void cpu_map_changed() {}
  void cpu_instruction(std::uint16_t, bool interrupt) { interrupts += interrupt ? 1 : 0; }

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
  void run(int instructions) {
    for (int i = 0; i < instructions; ++i) {
      cpu.step();
    }
  }
  void set_q(std::uint32_t value) {
    cpu.A = static_cast<std::uint8_t>(value);
    cpu.X = static_cast<std::uint8_t>(value >> 8);
    cpu.Y = static_cast<std::uint8_t>(value >> 16);
    cpu.Z = static_cast<std::uint8_t>(value >> 24);
  }
};

constexpr std::uint8_t kCarry = 0x01, kZero = 0x02, kOverflow = 0x40, kNegative = 0x80;

} // namespace

TEST_CASE("45GS02: the 4510's instructions are as they were", "[mega65][m45gs02]") {
  Board board;
  // LDA #$12, LDZ #$03, STA ($80),Z, INW $80, NEG, ASR A
  board.start({0xA9, 0x12, 0xA3, 0x03, 0x92, 0x80, 0xE3, 0x80, 0x42, 0x43});
  board.put(0x0080, {0x00, 0x30});
  board.run(3);
  CHECK(board.ram[0x3003] == 0x12);
  board.run(1);
  CHECK(board.ram[0x0080] == 0x01);
  board.run(1);
  CHECK(board.cpu.A == 0xEE);
  board.run(1);
  CHECK(board.cpu.A == 0xF7);
}

TEST_CASE("45GS02: NEG NEG makes Q of A, X, Y and Z", "[mega65][m45gs02]") {
  Board board;
  // LDQ $3000, CLC, ADCQ $3004, STQ $3008
  board.start({0x42, 0x42, 0xAD, 0x00, 0x30, 0x18, 0x42, 0x42, 0x6D, 0x04, 0x30, 0x42, 0x42, 0x8D, 0x08, 0x30});
  board.put(0x3000, {0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x70});
  board.run(3);
  CHECK(board.cpu.q() == 0x12345678);
  CHECK(board.cpu.A == 0x78);
  CHECK(board.cpu.Z == 0x12);
  board.run(4);
  CHECK(board.cpu.q() == 0x82345678);
  CHECK((board.cpu.P & kOverflow) != 0);
  CHECK((board.cpu.P & kNegative) != 0);
  CHECK((board.cpu.P & kCarry) == 0);
  board.run(3);
  CHECK(board.ram[0x3008] == 0x78);
  CHECK(board.ram[0x300B] == 0x82);
}

TEST_CASE("45GS02: Q's compare, subtraction, shifts and steps", "[mega65][m45gs02]") {
  Board board;
  // CPQ $3000, SEC, SBCQ $3000, INQ, DEQ, DEQ, ASLQ $3004, NEGQ
  board.start({0x42, 0x42, 0xCD, 0x00, 0x30, 0x38, 0x42, 0x42, 0xED, 0x00, 0x30, 0x42, 0x42, 0x1A,
               0x42, 0x42, 0x3A, 0x42, 0x42, 0x3A, 0x42, 0x42, 0x0E, 0x04, 0x30, 0x42, 0x42, 0x42});
  board.put(0x3000, {0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x80});
  board.set_q(0x00000001);
  board.run(3);
  CHECK((board.cpu.P & kZero) != 0);
  CHECK((board.cpu.P & kCarry) != 0);
  board.run(4);
  CHECK(board.cpu.q() == 0);
  CHECK((board.cpu.P & kZero) != 0);
  board.run(3);
  CHECK(board.cpu.q() == 1);
  board.run(6);
  CHECK(board.cpu.q() == 0xFFFFFFFF);
  CHECK((board.cpu.P & kNegative) != 0);
  board.run(3);
  CHECK(board.ram[0x3006] == 0x00);
  CHECK(board.ram[0x3007] == 0x01);
  CHECK((board.cpu.P & kCarry) != 0);
  board.run(3);
  CHECK(board.cpu.q() == 1);
}

TEST_CASE("45GS02: NOP before (bp),Z makes the pointer four bytes", "[mega65][m45gs02]") {
  Board board;
  // LDA #$5A, LDZ #$02, STA [$80],Z, LDA #0, LDA [$80],Z, then EOM alone and LDA ($80),Z
  board.start({0xA9, 0x5A, 0xA3, 0x02, 0xEA, 0x92, 0x80, 0xA9, 0x00, 0xEA, 0xB2, 0x80, 0xA9, 0x00, 0xB2, 0x80});
  board.put(0x0080, {0x00, 0x10, 0x00, 0x08});  // $08001000: the attic
  board.ram[0x1002] = 0x33;
  board.run(4);
  CHECK(board.far[0x08001002] == 0x5A);
  CHECK(board.ram[0x1002] == 0x33);
  board.run(3);
  CHECK(board.cpu.A == 0x5A);
  board.run(2);
  CHECK(board.cpu.A == 0x33);  // without the prefix it is the 4510's pointer of two bytes
}

TEST_CASE("45GS02: both prefixes reach Q anywhere, and only LDQ adds Z", "[mega65][m45gs02]") {
  Board board;
  // STQ [$80], LDZ #4, LDQ [$80],Z, LDQ ($84),Z
  board.start({0x42, 0x42, 0xEA, 0x92, 0x80, 0xA3, 0x04, 0x42, 0x42, 0xEA, 0xB2, 0x80,
               0xA3, 0x04, 0x42, 0x42, 0xB2, 0x84});
  board.put(0x0080, {0x00, 0x00, 0xF8, 0x0F, 0x00, 0x30});  // $0FF80000, and $3000
  board.put(0x3004, {0x44, 0x33, 0x22, 0x11});
  board.set_q(0xCAFEF00D);  // Z is $CA: were it added, the store would land elsewhere
  board.run(4);
  CHECK(board.far[0x0FF80000] == 0x0D);
  CHECK(board.far[0x0FF80003] == 0xCA);
  board.far[0x0FF80004] = 0x01;
  board.far[0x0FF80007] = 0x04;
  board.run(5);
  CHECK(board.cpu.q() == 0x04000001);
  board.run(4);
  CHECK(board.cpu.q() == 0x11223344);
}

TEST_CASE("45GS02: MAP sets megabytes with X or Z at $0F", "[mega65][m45gs02]") {
  Board board;
  // LDA #$FF, LDX #$0F, LDY #0, LDZ #0, MAP, LDA #$80, LDX #$8D, MAP, EOM
  board.start({0xA9, 0xFF, 0xA2, 0x0F, 0xA0, 0x00, 0xA3, 0x00, 0x5C, 0xA9, 0x80, 0xA2, 0x8D, 0x5C, 0xEA});
  board.run(5);
  CHECK(board.cpu.map_megabyte(0) == 0xFF);
  CHECK(board.cpu.map_enable() == 0);
  CHECK(board.cpu.interrupts_inhibited());
  board.run(4);
  CHECK(board.cpu.mapped(0x6800));
  CHECK_FALSE(board.cpu.mapped(0x4000));
  CHECK(board.cpu.translate(0x6800) == 0xFFDE800);  // the Book's example: the Ethernet buffer
  CHECK_FALSE(board.cpu.interrupts_inhibited());
}

TEST_CASE("45GS02: no interrupt between a prefix and its instruction", "[mega65][m45gs02]") {
  Board board;
  board.start({0x58, 0x42, 0x42, 0xAD, 0x00, 0x30, 0xEA, 0xEA});  // CLI, LDQ $3000
  board.put(0x5000, {0x40});
  board.put(0x6000, {0x40});
  board.run(1);
  board.cpu.set_irq(true);
  board.run(3);
  CHECK(board.interrupts == 0);
  CHECK(board.cpu.PC == 0x2006);
  board.run(1);
  CHECK(board.interrupts == 1);
}

TEST_CASE("45GS02: INC $D019 writes twice, any other address once", "[mega65][m45gs02]") {
  Board board;
  board.start({0xEE, 0x19, 0xD0, 0xEE, 0x00, 0x30});
  board.run(1);
  CHECK(board.writes_to_d019 == 2);
  const int before = board.cycles;
  board.run(1);
  CHECK(board.cycles - before == 5);  // three of the program, a read and a write
}

TEST_CASE("45GS02: reset uses the specification's status, stack and mapper values", "[mega65][m45gs02]") {
  Board board;
  board.start({});
  // Reset sets E, I and B: $20 + $04 + $10 = $34.
  CHECK(board.cpu.P == 0x34);
  CHECK(board.cpu.SP == 0x01FF);
  CHECK(board.cpu.Z == 0);
  CHECK(board.cpu.B == 0);
  CHECK(board.cpu.map_enable() == 0);
  CHECK(board.cpu.map_offset(0) == 0);
  CHECK(board.cpu.map_offset(1) == 0);
  CHECK(board.cpu.PC == 0x2000);
}

TEST_CASE("45GS02: decimal addition turns 99 plus 1 into 100 in packed decimal", "[mega65][m45gs02]") {
  Board board;
  // SED, LDA #$99, CLC, ADC #$01
  board.start({0xF8, 0xA9, 0x99, 0x18, 0x69, 0x01});
  board.run(4);
  CHECK(board.cpu.A == 0x00);
  CHECK((board.cpu.P & kCarry) != 0);
  CHECK((board.cpu.P & kZero) != 0);
  CHECK((board.cpu.P & kNegative) == 0);
}

TEST_CASE("45GS02: a saved NEG NEG prefix resumes the same flat Q operation", "[mega65][m45gs02]") {
  Board board;
  // NEG NEG, LDQ $3000, CLC, ADCQ $3004
  board.start({0x42, 0x42, 0xAD, 0x00, 0x30, 0x18, 0x42, 0x42, 0x6D, 0x04, 0x30});
  board.put(0x3000, {0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x70});
  board.run(2);
  CHECK(board.cpu.PC == 0x2002);

  std::vector<std::byte> state;
  {
    auto writer = vitrine::emu::StateArchive::writer(state);
    board.cpu.sync_state(writer);
  }

  Board loaded;
  loaded.start({});
  loaded.ram = board.ram;
  loaded.far = board.far;
  {
    auto reader = vitrine::emu::StateArchive::reader(state);
    loaded.cpu.sync_state(reader);
    reader.finish();
  }

  board.run(5);
  loaded.run(5);
  CHECK(loaded.cpu.q() == board.cpu.q());
  CHECK(loaded.cpu.P == board.cpu.P);
  CHECK(loaded.cpu.PC == board.cpu.PC);
  CHECK(loaded.ram == board.ram);
  CHECK(loaded.far == board.far);
}
