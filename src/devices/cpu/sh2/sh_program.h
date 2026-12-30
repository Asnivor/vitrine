// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 cpu/sh2-emu/src/instructions/alu.rs (sums with their limits)
// Modifications: Copyright (C) 2026 Vitrine contributors

// The instructions of Hitachi's SH-1 and SH-2, and the registers that they work on. What they cost, how memory is
// reached and what an exception does is the chip's, which derives from this: Sh7604 (SH-2) and Sh7021 (SH-1).

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace vitrine::devices {

enum class ShGeneration : std::uint8_t { One = 1, Two = 2 };

// What an instruction takes beside its own clock and its accesses.
enum class ShCost : std::uint8_t {
  LongProduct, // mul.l, dmuls.l, dmulu.l
  Sum,         // mac.w, mac.l, after they have read
  Sleep,
  Return,       // rte, after it has read
  StoreControl, // stc.l
  LoadControl,  // ldc.l
  Locked,       // tas.b
  Trap,         // trapa
  Change,       // the ones that work on a byte in memory
};

// The Chip has, and lets this class call:
//   template <int kBytes> std::uint32_t read(std::uint32_t address);
//   template <int kBytes> void write(std::uint32_t address, std::uint32_t value);
//   std::uint32_t read_locked(std::uint32_t address);           // a byte for tas.b
//   void prepare(std::uint32_t op, std::uint32_t need);         // before an instruction: its clock, and its waits
//   void spend(ShCost cost);
//   void multiplied(int clocks);                                // a product has begun
//   void raise(std::uint8_t vector, std::uint32_t back);
//   void jump_now(std::uint32_t target);                        // bt, bf
//   void jump_late(std::uint32_t target);                       // the next instruction comes first
template <class Chip, ShGeneration kGeneration>
class ShProgram {
public:
  [[nodiscard]] std::uint32_t pc() const { return pc_; }
  [[nodiscard]] std::uint32_t reg(std::size_t index) const { return r_[index]; }
  void set_reg(std::size_t index, std::uint32_t value) { r_[index] = value; }
  [[nodiscard]] std::uint32_t status() const { return sr(); }
  void set_status(std::uint32_t value) { set_sr(value); }
  [[nodiscard]] std::uint32_t procedure() const { return pr_; }
  [[nodiscard]] std::uint32_t global_base() const { return gbr_; }
  [[nodiscard]] std::uint32_t vector_base() const { return vbr_; }
  [[nodiscard]] std::uint32_t sum_high() const { return mach_; }
  [[nodiscard]] std::uint32_t sum_low() const { return macl_; }
  [[nodiscard]] bool asleep() const { return asleep_; }

protected:
  static constexpr std::uint8_t kNone = 0xFF;
  static constexpr std::size_t kStack = 15;
  enum Vector : std::uint8_t { kIllegal = 4, kIllegalSlot = 6, kAddressError = 9, kDmaAddressError = 10 };

  // ---- what an instruction needs, for the pipeline ----
  enum Need : std::uint8_t {
    kReadsN = 1,
    kReadsM = 2,
    kReads0 = 4,
    kMemory = 8,
    kResult = 16,     // of the multiplier
    kMultiplies = 32, // starts it
    kNewer = 64,      // the SH-1 doesn't have it
  };
  static constexpr std::size_t kNeeds = 0x1000;
  // All but two groups say what they are with the first and the last four bits, or the last eight.
  static constexpr std::size_t need_index(std::uint32_t op) {
    const std::uint32_t group = op >> 12;
    return group << 8 | (group == 8 || group == 12 ? op >> 8 & 15 : op & 0xFF);
  }
  static constexpr std::uint8_t uses_of(std::uint32_t index);
  static constexpr std::uint8_t need_of(std::uint32_t index);
  static constexpr std::array<std::uint8_t, kNeeds> make_needs() {
    std::array<std::uint8_t, kNeeds> needs{};
    for (std::uint32_t index = 0; index < kNeeds; ++index) {
      needs[index] = need_of(index);
    }
    return needs;
  }

  void clear_program() {
    r_.fill(0);
    pr_ = gbr_ = mach_ = macl_ = 0;
    t_ = s_ = q_ = m_ = false;
  }
  // ---- the program ----
  void execute(std::uint32_t op);
  void execute_0(std::uint32_t op);
  void execute_2(std::uint32_t op);
  void execute_3(std::uint32_t op);
  void execute_4(std::uint32_t op);
  void execute_6(std::uint32_t op);
  void execute_8(std::uint32_t op);
  void execute_c(std::uint32_t op);
  void execute_control(std::uint32_t op);
  void illegal();
  [[nodiscard]] bool in_slot() {
    if (!slot_) {
      return false;
    }
    bad_slot_ = true;
    return true;
  }

  [[nodiscard]] std::uint32_t sr() const {
    return (m_ ? 0x200U : 0U) | (q_ ? 0x100U : 0U) | static_cast<std::uint32_t>(mask_) << 4 | (s_ ? 2U : 0U) |
           (t_ ? 1U : 0U);
  }
  void set_sr(std::uint32_t value) {
    m_ = (value & 0x200) != 0;
    q_ = (value & 0x100) != 0;
    mask_ = static_cast<std::uint8_t>(value >> 4 & 15);
    s_ = (value & 2) != 0;
    t_ = (value & 1) != 0;
  }
  [[nodiscard]] std::int64_t sum() const { return static_cast<std::int64_t>(std::uint64_t{mach_} << 32 | macl_); }
  void set_sum(std::int64_t value) {
    mach_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(value) >> 32);
    macl_ = static_cast<std::uint32_t>(value);
  }
  void loaded(std::size_t index, std::uint32_t value) {
    r_[index] = value;
    late_ = static_cast<std::uint8_t>(index);
  }

  static constexpr std::uint32_t signed_byte(std::uint32_t value) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int8_t>(value)));
  }
  static constexpr std::uint32_t signed_word(std::uint32_t value) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)));
  }
  void sync_program(emu::StateArchive& archive) {
    archive.sync_array("registers", std::span(r_));
    archive.sync("pc", pc_);
    archive.sync("pr", pr_);
    archive.sync("gbr", gbr_);
    archive.sync("vbr", vbr_);
    archive.sync("mach", mach_);
    archive.sync("macl", macl_);
    std::uint32_t status = sr();
    archive.sync("sr", status);
    if (archive.is_reading()) {
      set_sr(status);
    }
    archive.sync("late", late_);
    archive.sync("shielded", shielded_);
    archive.sync("asleep", asleep_);
  }

  std::array<std::uint32_t, 16> r_{};
  std::uint32_t pc_ = 0;   // of the next instruction
  std::uint32_t here_ = 0; // what a program's addresses near itself count from
  std::uint32_t pr_ = 0;
  std::uint32_t gbr_ = 0;
  std::uint32_t vbr_ = 0;
  std::uint32_t mach_ = 0;
  std::uint32_t macl_ = 0;
  std::uint8_t mask_ = 15;
  bool t_ = false;
  bool s_ = false;
  bool q_ = false;
  bool m_ = false;
  std::uint8_t late_ = kNone; // the register that the last instruction loads
  bool shielded_ = false;     // no interrupt after this instruction
  bool asleep_ = false;
  bool slot_ = false;     // this instruction comes after a jump's
  bool bad_slot_ = false; // and it is one that can't

private:
  friend Chip;
  ShProgram() = default;
  Chip& chip() { return static_cast<Chip&>(*this); }
};

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::illegal() {
  if (!in_slot()) {
    chip().raise(kIllegal, pc_ - 2);
  }
}

template <class Chip, ShGeneration kGeneration>
constexpr std::uint8_t ShProgram<Chip, kGeneration>::uses_of(std::uint32_t index) {
  const std::uint32_t group = index >> 8;
  const std::uint32_t low = index & 0xFF;
  const std::uint32_t last = index & 15;
  switch (group) {
  case 0x0:
    if (last >= 0x4 && last <= 0x6) {
      return kReadsN | kReadsM | kReads0 | kMemory;
    }
    if (last >= 0xC && last <= 0xE) {
      return kReadsM | kReads0 | kMemory;
    }
    if (last == 0x7) {
      return kReadsN | kReadsM | kMultiplies;
    }
    if (last == 0xF) {
      return kReadsN | kReadsM | kMemory | kMultiplies;
    }
    if (low == 0x0A || low == 0x1A || low == 0x28) {
      return kResult;
    }
    return low == 0x03 || low == 0x23 ? kReadsN : 0;
  case 0x1:
    return kReadsN | kReadsM | kMemory;
  case 0x2:
    return static_cast<std::uint8_t>(kReadsN | kReadsM | (last <= 6 ? kMemory : 0) | (last >= 0xE ? kMultiplies : 0));
  case 0x3:
    return static_cast<std::uint8_t>(kReadsN | kReadsM | (last == 0x5 || last == 0xD ? kMultiplies : 0));
  case 0x4:
    if (last == 0xF) {
      return kReadsN | kReadsM | kMemory | kMultiplies;
    }
    if (low == 0x02 || low == 0x12 || low == 0x06 || low == 0x16) {
      return kReadsN | kMemory | kResult;
    }
    if (low == 0x0A || low == 0x1A) {
      return kReadsN | kResult;
    }
    return static_cast<std::uint8_t>(kReadsN |
                                     (last == 2 || last == 3 || last == 6 || last == 7 || low == 0x1B ? kMemory : 0));
  case 0x5:
    return kReadsM | kMemory;
  case 0x6:
    return static_cast<std::uint8_t>(kReadsM | (last <= 6 && last != 3 ? kMemory : 0));
  case 0x7:
    return kReadsN;
  case 0x8: // by the second digit; the register is where others have Rm
    switch (low) {
    case 0x0:
    case 0x1:
      return kReadsM | kReads0 | kMemory;
    case 0x4:
    case 0x5:
      return kReadsM | kMemory;
    case 0x8:
      return kReads0;
    default:
      return 0;
    }
  case 0x9:
  case 0xD:
    return kMemory;
  case 0xC:
    return static_cast<std::uint8_t>((low == 3 || low == 7 || (low >= 8 && low < 12) ? 0 : kMemory) |
                                     (low <= 2 || low >= 8 ? kReads0 : 0));
  default:
    return 0;
  }
}

template <class Chip, ShGeneration kGeneration>
constexpr std::uint8_t ShProgram<Chip, kGeneration>::need_of(std::uint32_t index) {
  const std::uint32_t group = index >> 8;
  const std::uint32_t low = index & 0xFF;
  const std::uint32_t last = index & 15;
  const bool newer = (group == 0x0 && (last == 0x7 || last == 0xF || low == 0x03 || low == 0x23)) ||
                     (group == 0x3 && (last == 0x5 || last == 0xD)) || (group == 0x4 && low == 0x10) ||
                     (group == 0x8 && (low == 0xD || low == 0xF));
  return static_cast<std::uint8_t>(uses_of(index) | (newer ? kNewer : 0));
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute(std::uint32_t op) {
  static constexpr std::array<std::uint8_t, kNeeds> kNeedTable = make_needs();
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t need = kNeedTable[need_index(op)];
  if constexpr (kGeneration == ShGeneration::One) {
    if ((need & kNewer) != 0) {
      illegal();
      return;
    }
  }
  chip().prepare(op, need);
  switch (op >> 12) {
  case 0x0:
    execute_0(op);
    break;
  case 0x1: // MOV.L Rm,@(disp,Rn)
    chip().template write<4>(r_[n] + (op & 15) * 4, r_[m]);
    break;
  case 0x2:
    execute_2(op);
    break;
  case 0x3:
    execute_3(op);
    break;
  case 0x4:
    execute_4(op);
    break;
  case 0x5: // MOV.L @(disp,Rm),Rn
    loaded(n, chip().template read<4>(r_[m] + (op & 15) * 4));
    break;
  case 0x6:
    execute_6(op);
    break;
  case 0x7: // ADD #imm,Rn
    r_[n] += signed_byte(op);
    break;
  case 0x8:
    execute_8(op);
    break;
  case 0x9: // MOV.W @(disp,PC),Rn
    loaded(n, signed_word(chip().template read<2>(here_ + (op & 0xFF) * 2)));
    break;
  case 0xA: // BRA
  case 0xB: // BSR
    if (!in_slot()) {
      const std::uint32_t target = here_ + ((op & 0xFFF) ^ 0x800) * 2 - 0x1000;
      if ((op & 0x1000) != 0) {
        pr_ = here_;
      }
      chip().jump_late(target);
    }
    break;
  case 0xC:
    execute_c(op);
    break;
  case 0xD: // MOV.L @(disp,PC),Rn
    loaded(n, chip().template read<4>((here_ & ~3U) + (op & 0xFF) * 4));
    break;
  case 0xE: // MOV #imm,Rn
    r_[n] = signed_byte(op);
    break;
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_0(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  switch (op & 15) {
  case 0x4: // MOV.B Rm,@(R0,Rn)
    chip().template write<1>(r_[n] + r_[0], r_[m]);
    return;
  case 0x5:
    chip().template write<2>(r_[n] + r_[0], r_[m]);
    return;
  case 0x6:
    chip().template write<4>(r_[n] + r_[0], r_[m]);
    return;
  case 0x7: // MUL.L
    chip().multiplied(3);
    chip().spend(ShCost::LongProduct);
    macl_ = r_[n] * r_[m];
    return;
  case 0xC: // MOV.B @(R0,Rm),Rn
    loaded(n, signed_byte(chip().template read<1>(r_[m] + r_[0])));
    return;
  case 0xD:
    loaded(n, signed_word(chip().template read<2>(r_[m] + r_[0])));
    return;
  case 0xE:
    loaded(n, chip().template read<4>(r_[m] + r_[0]));
    return;
  case 0xF: { // MAC.L @Rm+,@Rn+
    const auto a = static_cast<std::int32_t>(chip().template read<4>(r_[n]));
    r_[n] += 4;
    const auto b = static_cast<std::int32_t>(chip().template read<4>(r_[m]));
    r_[m] += 4;
    chip().spend(ShCost::Sum);
    chip().multiplied(2);
    const std::int64_t product = std::int64_t{a} * b;
    const auto total =
        static_cast<std::int64_t>(static_cast<std::uint64_t>(sum()) + static_cast<std::uint64_t>(product));
    constexpr std::int64_t kMost = (std::int64_t{1} << 47) - 1;
    set_sum(s_ ? std::clamp(total, -kMost - 1, kMost) : total);
    return;
  }
  default:
    execute_control(op);
    return;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_control(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  switch (op & 0xFF) {
  case 0x02: // STC SR,Rn
    r_[n] = sr();
    shielded_ = true;
    return;
  case 0x12:
    r_[n] = gbr_;
    shielded_ = true;
    return;
  case 0x22:
    r_[n] = vbr_;
    shielded_ = true;
    return;
  case 0x03: // BSRF Rm
    if (!in_slot()) {
      const std::uint32_t target = here_ + r_[n];
      pr_ = here_;
      chip().jump_late(target);
    }
    return;
  case 0x23: // BRAF Rm
    if (!in_slot()) {
      chip().jump_late(here_ + r_[n]);
    }
    return;
  case 0x0A: // STS MACH,Rn
    r_[n] = mach_;
    shielded_ = true;
    return;
  case 0x1A:
    r_[n] = macl_;
    shielded_ = true;
    return;
  case 0x2A:
    r_[n] = pr_;
    shielded_ = true;
    return;
  case 0x29: // MOVT Rn
    r_[n] = t_ ? 1 : 0;
    return;
  default:
    break;
  }
  switch (op) {
  case 0x0008: // CLRT
    t_ = false;
    break;
  case 0x0018: // SETT
    t_ = true;
    break;
  case 0x0028: // CLRMAC
    mach_ = macl_ = 0;
    break;
  case 0x0009: // NOP
    break;
  case 0x0019: // DIV0U
    m_ = q_ = t_ = false;
    break;
  case 0x000B: // RTS
    if (!in_slot()) {
      chip().jump_late(pr_);
    }
    break;
  case 0x001B: // SLEEP
    if (!in_slot()) {
      chip().spend(ShCost::Sleep);
      asleep_ = true;
    }
    break;
  case 0x002B: // RTE
    if (!in_slot()) {
      const std::uint32_t target = chip().template read<4>(r_[kStack]);
      const std::uint32_t status = chip().template read<4>(r_[kStack] + 4);
      r_[kStack] += 8;
      chip().spend(ShCost::Return);
      set_sr(status);
      chip().jump_late(target);
    }
    break;
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_2(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t value = r_[m];
  switch (op & 15) {
  case 0x0: // MOV.B Rm,@Rn
    chip().template write<1>(r_[n], value);
    break;
  case 0x1:
    chip().template write<2>(r_[n], value);
    break;
  case 0x2:
    chip().template write<4>(r_[n], value);
    break;
  case 0x4: // MOV.B Rm,@-Rn
    r_[n] -= 1;
    chip().template write<1>(r_[n], value);
    break;
  case 0x5:
    r_[n] -= 2;
    chip().template write<2>(r_[n], value);
    break;
  case 0x6:
    r_[n] -= 4;
    chip().template write<4>(r_[n], value);
    break;
  case 0x7: // DIV0S
    q_ = r_[n] >> 31 != 0;
    m_ = value >> 31 != 0;
    t_ = q_ != m_;
    break;
  case 0x8: // TST
    t_ = (r_[n] & value) == 0;
    break;
  case 0x9:
    r_[n] &= value;
    break;
  case 0xA:
    r_[n] ^= value;
    break;
  case 0xB:
    r_[n] |= value;
    break;
  case 0xC: { // CMP/STR
    const std::uint32_t both = r_[n] ^ value;
    t_ = (both & 0xFF000000U) == 0 || (both & 0xFF0000) == 0 || (both & 0xFF00) == 0 || (both & 0xFF) == 0;
    break;
  }
  case 0xD: // XTRCT
    r_[n] = r_[n] >> 16 | value << 16;
    break;
  case 0xE: // MULU.W
    chip().multiplied(2);
    macl_ = (r_[n] & 0xFFFF) * (value & 0xFFFF);
    break;
  case 0xF: // MULS.W
    chip().multiplied(2);
    macl_ = signed_word(r_[n]) * signed_word(value);
    break;
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_3(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::uint32_t value = r_[op >> 4 & 15];
  const std::uint32_t old = r_[n];
  const auto a = static_cast<std::int32_t>(old);
  const auto b = static_cast<std::int32_t>(value);
  switch (op & 15) {
  case 0x0: // CMP/EQ
    t_ = old == value;
    break;
  case 0x2: // CMP/HS
    t_ = old >= value;
    break;
  case 0x3: // CMP/GE
    t_ = a >= b;
    break;
  case 0x4: { // DIV1: one bit of a quotient
    const bool out = old >> 31 != 0;
    const std::uint32_t shifted = old << 1 | (t_ ? 1U : 0U);
    const bool minus = q_ == m_;
    r_[n] = minus ? shifted - value : shifted + value;
    const bool carry = minus ? shifted < value : r_[n] < shifted;
    q_ = (out != carry) != m_;
    t_ = q_ == m_;
    break;
  }
  case 0x5: // DMULU.L
    chip().multiplied(3);
    chip().spend(ShCost::LongProduct);
    set_sum(static_cast<std::int64_t>(std::uint64_t{old} * value));
    break;
  case 0x6: // CMP/HI
    t_ = old > value;
    break;
  case 0x7: // CMP/GT
    t_ = a > b;
    break;
  case 0x8:
    r_[n] = old - value;
    break;
  case 0xA: { // SUBC
    const std::uint64_t result = std::uint64_t{old} - value - (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = (result >> 32 & 1) != 0;
    break;
  }
  case 0xB: // SUBV
    r_[n] = old - value;
    t_ = (((old ^ value) & (old ^ r_[n])) >> 31) != 0;
    break;
  case 0xC:
    r_[n] = old + value;
    break;
  case 0xD: // DMULS.L
    chip().multiplied(3);
    chip().spend(ShCost::LongProduct);
    set_sum(std::int64_t{a} * b);
    break;
  case 0xE: { // ADDC
    const std::uint64_t result = std::uint64_t{old} + value + (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = result >> 32 != 0;
    break;
  }
  case 0xF: // ADDV
    r_[n] = old + value;
    t_ = ((~(old ^ value) & (old ^ r_[n])) >> 31) != 0;
    break;
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_4(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  std::uint32_t& reg = r_[n];
  if ((op & 15) == 0xF) { // MAC.W @Rm+,@Rn+
    const std::size_t m = op >> 4 & 15;
    const auto a = static_cast<std::int16_t>(chip().template read<2>(r_[n]));
    r_[n] += 2;
    const auto b = static_cast<std::int16_t>(chip().template read<2>(r_[m]));
    r_[m] += 2;
    chip().spend(ShCost::Sum);
    chip().multiplied(1);
    const std::int64_t product = std::int64_t{a} * b;
    if (s_) {
      const std::int64_t total = static_cast<std::int32_t>(macl_) + product;
      const std::int64_t kept = std::clamp<std::int64_t>(total, std::numeric_limits<std::int32_t>::min(),
                                                         std::numeric_limits<std::int32_t>::max());
      macl_ = static_cast<std::uint32_t>(kept);
      if (kept != total) {
        mach_ |= 1;
      }
    } else if constexpr (kGeneration == ShGeneration::One) { // a sum of 42 bits, whose sign fills the register
      const std::uint64_t total = static_cast<std::uint64_t>(sum()) + static_cast<std::uint64_t>(product);
      constexpr std::uint32_t kSign = 0x200;
      const auto upper = static_cast<std::uint32_t>(total >> 32) & 0x3FF;
      mach_ = (upper ^ kSign) - kSign;
      macl_ = static_cast<std::uint32_t>(total);
    } else {
      set_sum(static_cast<std::int64_t>(static_cast<std::uint64_t>(sum()) + static_cast<std::uint64_t>(product)));
    }
    return;
  }
  // The registers beside the sixteen, to the stack and from it
  const auto store = [&](std::uint32_t value) {
    reg -= 4;
    chip().template write<4>(reg, value);
    shielded_ = true;
  };
  const auto load = [&] {
    const std::uint32_t value = chip().template read<4>(reg);
    reg += 4;
    shielded_ = true;
    return value;
  };
  switch (op & 0xFF) {
  case 0x00: // SHLL
  case 0x20: // SHAL
    t_ = reg >> 31 != 0;
    reg <<= 1;
    break;
  case 0x01: // SHLR
    t_ = (reg & 1) != 0;
    reg >>= 1;
    break;
  case 0x21: // SHAR
    t_ = (reg & 1) != 0;
    reg = reg >> 1 | (reg & 0x80000000U);
    break;
  case 0x04: // ROTL
    t_ = reg >> 31 != 0;
    reg = reg << 1 | reg >> 31;
    break;
  case 0x05: // ROTR
    t_ = (reg & 1) != 0;
    reg = reg >> 1 | reg << 31;
    break;
  case 0x24: { // ROTCL
    const bool out = reg >> 31 != 0;
    reg = reg << 1 | (t_ ? 1U : 0U);
    t_ = out;
    break;
  }
  case 0x25: { // ROTCR
    const bool out = (reg & 1) != 0;
    reg = reg >> 1 | (t_ ? 0x80000000U : 0U);
    t_ = out;
    break;
  }
  case 0x08:
    reg <<= 2;
    break;
  case 0x18:
    reg <<= 8;
    break;
  case 0x28:
    reg <<= 16;
    break;
  case 0x09:
    reg >>= 2;
    break;
  case 0x19:
    reg >>= 8;
    break;
  case 0x29:
    reg >>= 16;
    break;
  case 0x10: // DT
    t_ = --reg == 0;
    break;
  case 0x11: // CMP/PZ
    t_ = reg >> 31 == 0;
    break;
  case 0x15: // CMP/PL
    t_ = reg >> 31 == 0 && reg != 0;
    break;
  case 0x02: // STS.L MACH,@-Rn
    store(mach_);
    break;
  case 0x12:
    store(macl_);
    break;
  case 0x22:
    store(pr_);
    break;
  case 0x03: // STC.L SR,@-Rn
    chip().spend(ShCost::StoreControl);
    store(sr());
    break;
  case 0x13:
    chip().spend(ShCost::StoreControl);
    store(gbr_);
    break;
  case 0x23:
    chip().spend(ShCost::StoreControl);
    store(vbr_);
    break;
  case 0x06: // LDS.L @Rm+,MACH
    mach_ = load();
    break;
  case 0x16:
    macl_ = load();
    break;
  case 0x26:
    pr_ = load();
    break;
  case 0x07: // LDC.L @Rm+,SR
    chip().spend(ShCost::LoadControl);
    set_sr(load());
    break;
  case 0x17:
    chip().spend(ShCost::LoadControl);
    gbr_ = load();
    break;
  case 0x27:
    chip().spend(ShCost::LoadControl);
    vbr_ = load();
    break;
  case 0x0A: // LDS Rm,MACH
    mach_ = reg;
    shielded_ = true;
    break;
  case 0x1A:
    macl_ = reg;
    shielded_ = true;
    break;
  case 0x2A:
    pr_ = reg;
    shielded_ = true;
    break;
  case 0x0E: // LDC Rm,SR
    set_sr(reg);
    shielded_ = true;
    break;
  case 0x1E:
    gbr_ = reg;
    shielded_ = true;
    break;
  case 0x2E:
    vbr_ = reg;
    shielded_ = true;
    break;
  case 0x0B: // JSR
    if (!in_slot()) {
      const std::uint32_t target = reg;
      pr_ = here_;
      chip().jump_late(target);
    }
    break;
  case 0x2B: // JMP
    if (!in_slot()) {
      chip().jump_late(reg);
    }
    break;
  case 0x1B: { // TAS.B, past the cache
    const std::uint32_t address = reg;
    const std::uint32_t value = chip().read_locked(address);
    chip().spend(ShCost::Locked);
    t_ = value == 0;
    chip().template write<1>(address, value | 0x80);
    break;
  }
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_6(std::uint32_t op) {
  const std::size_t n = op >> 8 & 15;
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t value = r_[m];
  switch (op & 15) {
  case 0x0: // MOV.B @Rm,Rn
    loaded(n, signed_byte(chip().template read<1>(value)));
    break;
  case 0x1:
    loaded(n, signed_word(chip().template read<2>(value)));
    break;
  case 0x2:
    loaded(n, chip().template read<4>(value));
    break;
  case 0x3:
    r_[n] = value;
    break;
  case 0x4: // MOV.B @Rm+,Rn: what is loaded counts if both are one
    r_[m] = value + 1;
    loaded(n, signed_byte(chip().template read<1>(value)));
    break;
  case 0x5:
    r_[m] = value + 2;
    loaded(n, signed_word(chip().template read<2>(value)));
    break;
  case 0x6:
    r_[m] = value + 4;
    loaded(n, chip().template read<4>(value));
    break;
  case 0x7:
    r_[n] = ~value;
    break;
  case 0x8: // SWAP.B
    r_[n] = (value & 0xFFFF0000U) | (value >> 8 & 0xFF) | (value & 0xFF) << 8;
    break;
  case 0x9: // SWAP.W
    r_[n] = value >> 16 | value << 16;
    break;
  case 0xA: { // NEGC
    const std::uint64_t result = std::uint64_t{0} - value - (t_ ? 1U : 0U);
    r_[n] = static_cast<std::uint32_t>(result);
    t_ = (result >> 32 & 1) != 0;
    break;
  }
  case 0xB:
    r_[n] = 0U - value;
    break;
  case 0xC: // EXTU.B
    r_[n] = value & 0xFF;
    break;
  case 0xD:
    r_[n] = value & 0xFFFF;
    break;
  case 0xE: // EXTS.B
    r_[n] = signed_byte(value);
    break;
  default:
    r_[n] = signed_word(value);
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_8(std::uint32_t op) {
  const std::size_t m = op >> 4 & 15;
  const std::uint32_t low = op & 15;
  const std::uint32_t target = here_ + signed_byte(op) * 2;
  switch (op >> 8 & 15) {
  case 0x0: // MOV.B R0,@(disp,Rn)
    chip().template write<1>(r_[m] + low, r_[0]);
    break;
  case 0x1:
    chip().template write<2>(r_[m] + low * 2, r_[0]);
    break;
  case 0x4: // MOV.B @(disp,Rm),R0
    loaded(0, signed_byte(chip().template read<1>(r_[m] + low)));
    break;
  case 0x5:
    loaded(0, signed_word(chip().template read<2>(r_[m] + low * 2)));
    break;
  case 0x8: // CMP/EQ #imm,R0
    t_ = r_[0] == signed_byte(op);
    break;
  case 0x9: // BT
  case 0xB: // BF
    if (!in_slot() && t_ == ((op & 0x200) == 0)) {
      chip().jump_now(target);
    }
    break;
  case 0xD: // BT/S
  case 0xF: // BF/S
    if (!in_slot() && t_ == ((op & 0x200) == 0)) {
      chip().jump_late(target);
    }
    break;
  default:
    illegal();
    break;
  }
}

template <class Chip, ShGeneration kGeneration>
void ShProgram<Chip, kGeneration>::execute_c(std::uint32_t op) {
  const std::uint32_t low = op & 0xFF;
  // On a byte in memory, by GBR and R0
  const auto change = [&](auto&& how) {
    const std::uint32_t address = gbr_ + r_[0];
    const std::uint32_t value = chip().template read<1>(address);
    chip().spend(ShCost::Change);
    chip().template write<1>(address, how(value));
  };
  switch (op >> 8 & 15) {
  case 0x0: // MOV.B R0,@(disp,GBR)
    chip().template write<1>(gbr_ + low, r_[0]);
    break;
  case 0x1:
    chip().template write<2>(gbr_ + low * 2, r_[0]);
    break;
  case 0x2:
    chip().template write<4>(gbr_ + low * 4, r_[0]);
    break;
  case 0x3: // TRAPA
    if (!in_slot()) {
      chip().spend(ShCost::Trap);
      chip().raise(static_cast<std::uint8_t>(low), pc_);
    }
    break;
  case 0x4: // MOV.B @(disp,GBR),R0
    loaded(0, signed_byte(chip().template read<1>(gbr_ + low)));
    break;
  case 0x5:
    loaded(0, signed_word(chip().template read<2>(gbr_ + low * 2)));
    break;
  case 0x6:
    loaded(0, chip().template read<4>(gbr_ + low * 4));
    break;
  case 0x7: // MOVA
    r_[0] = (here_ & ~3U) + low * 4;
    break;
  case 0x8:
    t_ = (r_[0] & low) == 0;
    break;
  case 0x9:
    r_[0] &= low;
    break;
  case 0xA:
    r_[0] ^= low;
    break;
  case 0xB:
    r_[0] |= low;
    break;
  case 0xC: // TST.B #imm,@(R0,GBR)
    t_ = (chip().template read<1>(gbr_ + r_[0]) & low) == 0;
    chip().spend(ShCost::Change);
    break;
  case 0xD:
    change([low](std::uint32_t value) { return value & low; });
    break;
  case 0xE:
    change([low](std::uint32_t value) { return value ^ low; });
    break;
  default:
    change([low](std::uint32_t value) { return value | low; });
    break;
  }
}

} // namespace vitrine::devices
