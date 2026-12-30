// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/cpu/huc6280/huc6280.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>

namespace {
using vitrine::devices::HuC6280;

struct Fixture {
  HuC6280 cpu;
  std::array<std::uint8_t, 65536> memory{};
  int clocks = 0;
  int port = -1;
  int assert_at = -1;
  std::uint32_t last_write = 0;
  void advance(int count) {
    clocks += count;
    if (clocks == assert_at) {
      cpu.requests_ |= HuC6280::Irq1;
    }
  }
  std::uint8_t read(std::uint32_t address, bool) { return memory[address & 65535]; }
  void write(std::uint32_t address, std::uint8_t value) {
    last_write = address;
    memory[address & 65535] = value;
  }
  void store(int index, std::uint8_t value) {
    port = index;
    memory[0] = value;
  }
  Fixture() {
    cpu.mpr_ = {0, 1, 2, 3, 4, 5, 6, 7};
    cpu.pc_ = 0x8000;
    cpu.divider_ = 3;
  }
  int execute(std::initializer_list<std::uint8_t> program) {
    std::copy(program.begin(), program.end(), memory.begin() + cpu.pc_);
    clocks = 0;
    cpu.step(*this);
    return clocks / 3;
  }
};

// Uniform $40 operands make even the indirect reads fetch $40. Start with
// N,V,Z,C clear. BBR6 and BBS6 are the exceptions to the other bit branches.
TEST_CASE("HuC6280 opcode matrix, data paths and flags", "[huc6280]") {
  constexpr int kCycles[16][16] = {
      {8, 7, 3, 5, 6, 4, 6, 7, 3, 2, 2, 2, 7, 5, 7, 8},  {4, 7, 7, 5, 6, 4, 6, 7, 2, 5, 2, 2, 7, 5, 7, 8},
      {7, 7, 3, 5, 4, 4, 6, 7, 4, 2, 2, 2, 5, 5, 7, 8},  {2, 7, 7, 2, 4, 4, 6, 7, 2, 5, 2, 2, 5, 5, 7, 8},
      {7, 7, 3, 4, 8, 4, 6, 7, 3, 2, 2, 2, 4, 5, 7, 8},  {4, 7, 7, 5, 3, 4, 6, 7, 2, 5, 3, 2, 2, 5, 7, 8},
      {7, 7, 2, 2, 4, 4, 6, 7, 4, 2, 2, 2, 7, 5, 7, 6},  {2, 7, 7, 23, 4, 4, 6, 7, 2, 5, 4, 2, 7, 5, 7, 8},
      {4, 7, 2, 7, 4, 4, 4, 7, 2, 2, 2, 2, 5, 5, 5, 6},  {4, 7, 7, 8, 4, 4, 4, 7, 2, 5, 2, 2, 5, 5, 5, 6},
      {2, 7, 2, 7, 4, 4, 4, 7, 2, 2, 2, 2, 5, 5, 5, 6},  {2, 7, 7, 8, 4, 4, 4, 7, 2, 5, 2, 2, 5, 5, 5, 6},
      {2, 7, 2, 23, 4, 4, 6, 7, 2, 2, 2, 2, 5, 5, 7, 6}, {4, 7, 7, 23, 3, 4, 6, 7, 2, 5, 3, 2, 2, 5, 7, 6},
      {2, 7, 2, 23, 4, 4, 6, 7, 2, 2, 2, 2, 5, 5, 7, 8}, {2, 7, 7, 23, 2, 4, 6, 7, 2, 5, 4, 2, 2, 5, 7, 6}};
  for (int code = 0; code < 256; ++code) {
    Fixture bus;
    auto& cpu = bus.cpu;
    cpu.a_ = 0x81;
    cpu.x_ = 2;
    cpu.y_ = 3;
    bus.memory.fill(0x40);
    auto opcode = static_cast<std::uint8_t>(code);
    int size = 0;
    auto text = HuC6280::disassemble(0x8000, {opcode, 64, 64, 64, 64, 1, 0}, size);
    auto name = text.substr(0, 3);
    CAPTURE(code, text);
    bus.execute({opcode, 64, 64, 64, 64, 1, 0});
    CHECK(bus.clocks == 3 * kCycles[code >> 4][code & 15] + (code == 0x54 ? 9 : 0));
    int flags = 0x14;
    int accumulator = 0x81, x = 2, y = 3, stack = 255;
    int pc = 0x8000 + size;
    int stored = -1;
    int bit = 1 << ((code >> 4) & 7);
    if (name == "ORA" || name == "EOR" || name == "ADC") {
      accumulator = 0xc1;
      flags = 0x94;
    }
    if (name == "AND") {
      accumulator = 0;
      flags = 0x16;
    }
    if (name == "SBC") {
      accumulator = 64;
      flags = 0x55;
    }
    if (name == "CMP") {
      flags = 0x15;
    }
    if (name == "CPX" || name == "CPY") {
      flags = 0x94;
    }
    if (name == "TST") {
      flags = 0x54;
    }
    if (name == "BIT" || name == "TRB" || name == "TSB") {
      flags = 0x56;
    }
    if (name == "TRB") {
      stored = 64;
    }
    if (name == "TSB") {
      stored = 0xc1;
    }
    if (name == "RMB") {
      stored = 64 & ~bit;
    }
    if (name == "SMB") {
      stored = 64 | bit;
    }
    if (name == "STA") {
      stored = 129;
    }
    if (name == "STX") {
      stored = 2;
    }
    if (name == "STY") {
      stored = 3;
    }
    if (name == "STZ") {
      stored = 0;
    }
    if (name == "LDA" || name == "PLA") {
      accumulator = 64;
    }
    if (name == "LDX" || name == "PLX") {
      x = 64;
    }
    if (name == "LDY" || name == "PLY") {
      y = 64;
    }
    if (name == "SAX") {
      x = 129;
      accumulator = 2;
    }
    if (name == "SAY") {
      y = 129;
      accumulator = 3;
    }
    if (name == "SXY") {
      x = 3;
      y = 2;
    }
    if (name == "CLA") {
      accumulator = 0;
    }
    if (name == "CLX") {
      x = 0;
    }
    if (name == "CLY") {
      y = 0;
    }
    if (name == "TAX") {
      x = 129;
      flags = 0x94;
    }
    if (name == "TAY") {
      y = 129;
      flags = 0x94;
    }
    if (name == "TXA") {
      accumulator = 2;
    }
    if (name == "TYA") {
      accumulator = 3;
    }
    if (name == "TSX") {
      x = 255;
      flags = 0x94;
    }
    if (name == "TXS") {
      stack = 2;
    }
    if (name == "INX") {
      ++x;
    }
    if (name == "INY") {
      ++y;
    }
    if (name == "DEX") {
      --x;
    }
    if (name == "DEY") {
      --y;
    }
    if (name == "SEC") {
      flags = 0x15;
    }
    if (name == "SED") {
      flags = 0x1c;
    }
    if (name == "CLI") {
      flags = 0x10;
    }
    if (name == "SET") {
      flags = 0x34;
    }
    if (name == "TAM") {
      CHECK(cpu.mpr_[6] == 129);
    }
    if (name == "TMA") {
      accumulator = 6;
    }
    if (name == "PLP") {
      flags = 0x50;
    }
    if (name.starts_with("PL")) {
      stack = 0;
    }
    if (name.starts_with("PH")) {
      stack = 254;
      stored = name == "PHP" ? 20 : name == "PHA" ? 129 : name == "PHX" ? 2 : 3;
    }
    if (name == "ASL" || name == "ROL" || name == "LSR" || name == "ROR") {
      bool left = name == "ASL" || name == "ROL";
      if (size == 1) {
        accumulator = left ? 2 : 64;
        flags = 0x15;
      } else {
        stored = left ? 128 : 32;
        flags = left ? 0x94 : 0x14;
      }
    }
    if (name == "INC" || name == "DEC") {
      int delta = name == "INC" ? 1 : -1;
      if (size == 1) {
        accumulator += delta;
        flags = 0x94;
      } else {
        stored = 64 + delta;
      }
    }
    if (name == "BPL" || name == "BVC" || name == "BCC" || name == "BNE" || name == "BRA" ||
        (name == "BBR" && bit != 64) || (name == "BBS" && bit == 64)) {
      pc += 64;
    }
    if (name == "BSR") {
      pc += 64;
      stack = 253;
    }
    if (name == "JSR") {
      pc = 0x4040;
      stack = 253;
    }
    if (name == "JMP") {
      pc = 0x4040;
    }
    if (name == "RTS") {
      pc = 0x4041;
      stack = 1;
    }
    if (name == "RTI") {
      pc = 0x4040;
      stack = 2;
      flags = 64;
    }
    if (name == "BRK") {
      pc = 0x4040;
      stack = 252;
    }
    if (name == "ST0" || name == "ST1" || name == "ST2") {
      CHECK(bus.port == (name == "ST0" ? 0 : name == "ST1" ? 2 : 3));
      CHECK(bus.memory[0] == 64);
    }
    if (stored >= 0) {
      CHECK(bus.memory[bus.last_write] == stored);
    }
    CHECK(cpu.a_ == accumulator);
    CHECK(cpu.x_ == x);
    CHECK(cpu.y_ == y);
    CHECK(cpu.status_ == flags);
    CHECK(cpu.sp_ == stack);
    CHECK(cpu.pc_ == pc);
  }
}

TEST_CASE("HuC6280 SET, decimal mode and direct page wrap", "[huc6280]") {
  Fixture bus;
  auto& cpu = bus.cpu;
  cpu.x_ = 255;
  bus.memory[0x20ff] = 0x99;
  bus.execute({0xf8});
  bus.execute({0xf4});
  CHECK(bus.execute({0x69, 1}) == 6);
  CHECK(bus.memory[0x20ff] == 0);
  CHECK(cpu.a_ == 0);
  CHECK(cpu.status_ == 0x1f);
  CHECK(bus.execute({0xe9, 1}) == 3);
  CHECK(cpu.a_ == 0x99);
  CHECK(cpu.status_ == 0x9c);
  bus.memory[0x2000] = 0x50;
  bus.memory[0x5000] = 0xa5;
  bus.execute({0xb2, 255});
  CHECK(cpu.a_ == 0xa5);
  cpu.mpr_[2] = 0xff;
  CHECK(bus.execute({0x8d, 0, 0x44}) == 6);
  CHECK(bus.last_write == 0x1fe400);
  CHECK(bus.execute({0xad, 0, 0x40}) == 6);
}

TEST_CASE("HuC6280 block transfers finish before timer entry", "[huc6280]") {
  for (int code : {0x73, 0xc3, 0xd3, 0xe3, 0xf3}) {
    Fixture bus;
    auto& cpu = bus.cpu;
    cpu.status_ = 0;
    cpu.timer_control(1);
    cpu.advance_timer(3072 - 60);
    for (int i = -3; i <= 3; ++i) {
      bus.memory[0x3000 + i] = static_cast<std::uint8_t>(4 + i);
    }
    CHECK(bus.execute({static_cast<std::uint8_t>(code), 0, 0x30, 0, 0x40, 4, 0}) == 41);
    CHECK(bus.memory[0x4000] == (code == 0xd3 ? 7 : code == 0xe3 ? 6 : 4));
    CHECK(bus.memory[0x4001] == (code == 0xc3 || code == 0xd3 ? 0 : code == 0xe3 ? 7 : 5));
    CHECK(bus.memory[0x4003] == (code == 0x73 ? 7 : code == 0xf3 ? 5 : 0));
    CHECK(bus.memory[0x3ffd] == (code == 0xc3 ? 1 : 0));
    CHECK(cpu.pc_ == 0x8007);
    bus.memory[0xfffa] = 0x55;
    CHECK(bus.execute({0xea}) == 8);
    CHECK(cpu.pc_ == 0x55);
  }
}

TEST_CASE("HuC6280 IRQ priority, CLI delay and prescaler", "[huc6280]") {
  Fixture bus;
  auto& cpu = bus.cpu;
  cpu.reload_ = 1;
  cpu.timer_control(1);
  cpu.advance_timer(3071);
  cpu.timer_control(1);
  cpu.advance_timer(1);
  CHECK(cpu.counter_ == 0);
  CHECK(cpu.requests_ == 0);
  cpu.advance_timer(3072);
  CHECK(cpu.requests_ == 4);
  CHECK(cpu.counter_ == 1);
  cpu.timer_control(0);
  cpu.requests_ |= 3;
  cpu.disabled_ = 4;
  bus.memory[0xfff8] = 0x77;
  CHECK(bus.execute({0x58}) == 2);
  CHECK(bus.execute({0xea}) == 2);
  CHECK(bus.execute({0xea}) == 8);
  CHECK(cpu.pc_ == 0x77);
  CHECK(bus.memory[0x21fe] == 2);
  CHECK(bus.memory[0x21fd] == 0);
}

TEST_CASE("HuC6280 zero reload exposes borrow before requesting TIQ", "[huc6280]") {
  HuC6280 cpu;
  cpu.timer_control(1);
  cpu.advance_timer(HuC6280::kTimerPeriod - 15);
  CHECK(cpu.timer_value() == 0);
  cpu.advance_timer(3);
  CHECK(cpu.timer_value() == 127);
  CHECK(cpu.requests_ == 0);
  cpu.advance_timer(12);
  CHECK(cpu.timer_value() == 0);
  CHECK(cpu.requests_ == HuC6280::Timer);
}

TEST_CASE("HuC6280 samples the IRQ before the last cycle", "[huc6280]") {
  for (int edge : {3, 6}) {
    Fixture bus;
    bus.cpu.status_ = 0;
    bus.assert_at = edge;
    bus.memory[0xfff8] = 0x44;
    CHECK(bus.execute({0xea}) == 2);
    bus.assert_at = -1;
    if (edge == 6) {
      CHECK(bus.execute({0xea}) == 2);
    }
    CHECK(bus.execute({0xea}) == 8);
    CHECK(bus.cpu.pc_ == 0x44);
  }
}

TEST_CASE("HuC6280 reset fetches through bank zero and CSH changes speed mid-instruction", "[huc6280]") {
  Fixture bus;
  bus.memory[0x1ffe] = 0x12;
  bus.memory[0x1fff] = 0xe0;
  bus.memory[0x12] = 0xd4;
  bus.cpu.reset(bus);
  CHECK(bus.cpu.pc_ == 0xe012);
  CHECK(bus.clocks == 24);
  bus.cpu.step(bus);
  CHECK(bus.clocks == 51);
  CHECK(bus.cpu.divider_ == 3);
}

TEST_CASE("HuC6280 disassembly uses logical addresses", "[huc6280]") {
  int size = 0;
  CHECK(HuC6280::disassemble(0, {0x8f, 0x40, 0xfc}, size) == "BBS0 $40,$FFFF");
  CHECK(size == 3);
  CHECK(HuC6280::disassemble(0, {0x73, 1, 2, 3, 4, 5, 6}, size) == "TII $0201,$0403,$0605");
  CHECK(size == 7);
}
} // namespace
