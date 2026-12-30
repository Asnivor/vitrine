// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/cpu/m68000/m68k_in.lst, m68kmake.py, m68kcpu.cpp (the cycles of the
// 68070), Copyright (c) Karl Stenerud, Olivier Galibert

// The SCC68070's cycles, written as rules: a register costs nothing, a memory operand what its address and its words
// take, and each instruction has a time of its own on top.

#include "devices/soc/scc68070/scc68070.h"

#include <bit>

namespace vitrine::devices {

namespace {

struct Operand {
  unsigned mode;
  unsigned number;

  [[nodiscard]] bool is_register() const { return mode < 2; }
  // The modes with a word after the opcode, and those with two or an index.
  [[nodiscard]] bool is_long_address() const { return mode == 7 && number == 1; }
  [[nodiscard]] bool is_indexed() const { return mode == 6 || (mode == 7 && number == 3); }
  [[nodiscard]] bool is_displaced() const { return mode == 5 || (mode == 7 && (number == 0 || number == 2)); }
  [[nodiscard]] bool is_immediate() const { return mode == 7 && number == 4; }
};

constexpr int kOther = 4; // what isn't an instruction, before its exception's time

int fetch(Operand operand, bool is_long) {
  if (operand.is_register()) {
    return 0;
  }
  const int second = is_long ? 4 : 0;
  if (operand.is_displaced()) {
    return 8 + second;
  }
  if (operand.is_indexed()) {
    return 10 + second;
  }
  if (operand.is_long_address()) {
    return 12 + second;
  }
  return (operand.mode == 4 ? 6 : 4) + second;
}

// An address that is only worked out: by what a plain one, a displaced, an indexed and a long one take.
int place(Operand operand, int plain, int displaced, int indexed, int long_address) {
  if (operand.is_displaced()) {
    return displaced;
  }
  if (operand.is_indexed()) {
    return indexed;
  }
  return operand.is_long_address() ? long_address : plain;
}

// An instruction that changes its operand.
int change(Operand operand, bool is_long) {
  return operand.is_register() ? 7 : (is_long ? 15 : 11) + fetch(operand, is_long);
}

int bits_and_immediates(unsigned opcode, Operand operand, unsigned size) {
  const bool by_register = (opcode & 0x100) != 0;
  if (by_register && operand.mode == 1) { // MOVEP
    constexpr std::array<int, 4> kCycles = {22, 36, 25, 39};
    return kCycles[size];
  }
  if (by_register || (opcode & 0xF00) == 0x800) {
    const int number = by_register ? 0 : 7;
    if (operand.is_register()) {
      return number + (size == 0 ? 7 : 10);
    }
    return number + (size == 0 ? 7 : 14) + fetch(operand, false);
  }
  const bool is_long = size == 2;
  if (operand.is_register() || operand.is_immediate()) {
    return is_long ? 18 : 14;
  }
  if (opcode >> 9 == 6) { // CMPI doesn't write
    return (is_long ? 18 : 14) + fetch(operand, is_long);
  }
  return (is_long ? 26 : 18) + fetch(operand, is_long);
}

int move(unsigned opcode, Operand from) {
  const bool is_long = opcode >> 12 == 2;
  const Operand to{opcode >> 6 & 7, opcode >> 9 & 7};
  constexpr std::array<int, 7> kStores = {0, 0, 4, 4, 7, 11, 14};
  int store = to.mode < kStores.size() ? kStores[to.mode] : to.is_long_address() ? 12 : 8;
  if (is_long && !to.is_register()) {
    store += 4;
  }
  return 7 + store + fetch(from, is_long);
}

int single(unsigned opcode) {
  if (opcode < 0x4E50) {
    return kOther; // TRAP
  }
  if (opcode < 0x4E58) {
    return 25; // LINK
  }
  if (opcode < 0x4E60) {
    return 15; // UNLK
  }
  if (opcode < 0x4E70) {
    return 7; // MOVE USP
  }
  constexpr std::array<int, 8> kCycles = {154, 7, 13, 39, 4, 15, 10, 22}; // RESET NOP STOP RTE - RTS TRAPV RTR
  return kCycles[opcode & 7];
}

int others(unsigned opcode, Operand operand, unsigned size) {
  const bool is_long = size == 2;
  if ((opcode & 0x100) != 0) {
    return size == 3 ? 7 + place(operand, 4, 8, 12, 12) : 19 + fetch(operand, false); // LEA, CHK
  }
  const unsigned group = opcode >> 9 & 7;
  switch (group) {
  case 0:
  case 1:
  case 2:
  case 3:
    if (size == 3) { // MOVE from SR, to CCR, to SR
      return group == 0 ? change(operand, false) : 10 + fetch(operand, false);
    }
    return change(operand, is_long); // NEGX, CLR, NEG, NOT
  case 4:
    if (size == 0) { // NBCD
      return operand.is_register() ? 10 : 14 + fetch(operand, false);
    }
    if (operand.is_register()) { // SWAP, EXT
      return 7;
    }
    return size == 1 ? 18 + place(operand, 6, 10, 14, 14) : 23 + place(operand, 0, 4, 6, 8); // PEA, MOVEM
  case 5:
    if (size != 3) { // TST
      return 7 + fetch(operand, is_long);
    }
    if (operand.is_immediate()) {
      return kOther; // ILLEGAL
    }
    return operand.is_register() ? 10 : 15 + fetch(operand, false); // TAS
  case 6: {                                                         // MOVEM
    const bool by_program = operand.mode == 7 && operand.number == 3;
    return 26 + place(operand, 0, 4, by_program ? 7 : 6, 8);
  }
  default:
    return size < 2 ? single(opcode) : (size == 3 ? 7 : 18) + place(operand, 4, 6, 10, 8); // JMP, JSR
  }
}

// OR, SUB, CMP, AND and ADD with what shares their numbers.
int arithmetic(unsigned opcode, Operand operand, unsigned size) {
  const unsigned group = opcode >> 12;
  const bool upper = (opcode & 0x100) != 0;
  const bool logic = group == 0x8 || group == 0xC;
  if (size == 3) {
    if (logic) { // the products and quotients
      return (group == 0xC ? 76 : upper ? 169 : 130) + fetch(operand, false);
    }
    return 7 + fetch(operand, upper);
  }
  const bool is_long = size == 2;
  if (!upper) {
    return 7 + fetch(operand, is_long);
  }
  if (!operand.is_register()) {
    return change(operand, is_long);
  }
  const bool in_memory = operand.mode == 1;
  if (logic) {
    return size != 0 ? 13 : in_memory ? 31 : 10; // EXG, ABCD, SBCD
  }
  if (!in_memory) {
    return 7;
  }
  return group == 0xB ? (is_long ? 26 : 18) : (is_long ? 40 : 28); // CMPM, ADDX, SUBX
}

int instruction(unsigned opcode) {
  const Operand operand{opcode >> 3 & 7, opcode & 7};
  const unsigned size = opcode >> 6 & 3;
  switch (opcode >> 12) {
  case 0x0:
    return bits_and_immediates(opcode, operand, size);
  case 0x1:
  case 0x2:
  case 0x3:
    return move(opcode, operand);
  case 0x4:
    return others(opcode, operand, size);
  case 0x5:
    if (size != 3) { // ADDQ, SUBQ
      return change(operand, size == 2);
    }
    if (operand.is_register()) { // DBcc, Scc
      return operand.mode == 1 ? 14 : 13;
    }
    return 14 + fetch(operand, false);
  case 0x6: {
    const bool is_short = (opcode & 0xFF) != 0;
    if ((opcode & 0xF00) == 0x100) { // BSR
      return is_short ? 17 : 22;
    }
    return is_short ? 13 : 14;
  }
  case 0x7:
    return 7;
  case 0xE:
    return size == 3 ? 14 + fetch(operand, false) : 13;
  case 0xA:
  case 0xF:
    return kOther;
  default:
    return arithmetic(opcode, operand, size);
  }
}

const std::array<std::uint8_t, 0x10000>& table() {
  static const auto kTable = [] {
    std::array<std::uint8_t, 0x10000> cycles{};
    for (unsigned opcode = 0; opcode < cycles.size(); ++opcode) {
      cycles[opcode] = static_cast<std::uint8_t>(instruction(opcode));
    }
    return cycles;
  }();
  return kTable;
}

} // namespace

int scc68070_cycles(std::uint16_t opcode, std::uint16_t next, const std::array<std::uint32_t, 8>& data) {
  int cycles = table()[opcode];
  if ((opcode & 0xF000) == 0xE000 && (opcode & 0xC0) != 0xC0) { // three for each place that is shifted
    const unsigned field = opcode >> 9 & 7;
    const unsigned count = (opcode & 0x20) != 0 ? data[field] & 63 : (field != 0 ? field : 8);
    cycles += static_cast<int>(count) * 3;
  } else if ((opcode & 0xFB80) == 0x4880 && (opcode & 0x38) >= 0x10) { // MOVEM, by the registers in its list
    cycles += std::popcount(next) * ((opcode & 0x40) != 0 ? 11 : 7);
  }
  return cycles;
}

int scc68070_exception_cycles(unsigned vector) {
  constexpr int kInstruction = 38; // a trap, an illegal instruction, one that isn't allowed, a trace
  switch (vector) {
  case 2: // a bus error, an address error
  case 3:
    return 126;
  case 5: // a division by nought, CHK
  case 6:
    return 44;
  case 7: // TRAPV
    return 34;
  default:
    return vector == 15 || (vector >= 24 && vector < 32) || vector >= 48 ? 46 : kInstruction;
  }
}

} // namespace vitrine::devices
