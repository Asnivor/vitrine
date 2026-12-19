// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

std::uint32_t& ArmRegisters::reg(unsigned index, ArmMode bank) {
  if (index >= 8 && index < kPc) {
    if (bank == ArmMode::Fiq) {
      return registers_[16 + index - 8];
    }
    if (index >= 13 && bank != ArmMode::User) {
      return registers_[(bank == ArmMode::Irq ? 23 : 25) + index - 13];
    }
  }
  return registers_[index];
}

bool ArmRegisters::condition(unsigned code) const {
  const bool negative = (psr() & kNegative) != 0;
  const bool zero = (psr() & kZero) != 0;
  const bool carry = (psr() & kCarry) != 0;
  const bool overflow = (psr() & kOverflow) != 0;
  const bool predicates[] = {
      zero, carry, negative, overflow, carry && !zero, negative == overflow, !zero && negative == overflow, true};
  return predicates[code >> 1] != ((code & 1) != 0);
}

// VLSI pp. 2-31 to 2-34. Immediate zero has a distinct meaning for each shift.
// A register count of zero leaves C alone, even for ROR.
ArmShift ArmRegisters::shift(std::uint32_t value, unsigned type, unsigned amount, bool by_register, bool carry) {
  if (amount == 0 && (by_register || type == 0)) {
    return {value, carry};
  }
  if (amount == 0 && type == 3) {
    return {(value >> 1) | (carry ? kNegative : 0), (value & 1) != 0}; // RRX
  }
  if (amount == 0) {
    amount = 32;
  }
  switch (type) {
  case 0: // LSL
    return {amount < 32 ? value << amount : 0, amount <= 32 && ((value >> (32 - amount)) & 1) != 0};
  case 1: // LSR
    return {amount < 32 ? value >> amount : 0, amount <= 32 && ((value >> (amount - 1)) & 1) != 0};
  case 2: // ASR
    return {static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> std::min(amount, 31u)),
            ((value >> std::min(amount - 1, 31u)) & 1) != 0};
  default: // ROR
    value = std::rotr(value, static_cast<int>(amount));
    return {value, (value & kNegative) != 0};
  }
}

ArmShift ArmRegisters::shifted(std::uint32_t instruction) {
  const bool by_register = (instruction & kRegisterShift) != 0;
  const unsigned source = (instruction >> 8) & 15;
  const unsigned amount = by_register ? (source == kPc ? ahead(8) : reg(source)) & 255 : (instruction >> 7) & 31;
  return shift(operand(instruction & 15, by_register ? 12 : 8), (instruction >> 5) & 3, amount, by_register,
               (psr() & kCarry) != 0);
}

void ArmRegisters::status(std::uint32_t value) {
  const auto mask = mode() == ArmMode::User ? kFlags : ~kProgram;
  registers_[kPc] = (registers_[kPc] & ~mask) | (value & mask);
}

void ArmRegisters::flags(std::uint32_t value, bool carry, bool overflow) {
  registers_[kPc] = (registers_[kPc] & ~kFlags) | (value & kNegative) | (value == 0 ? kZero : 0) |
                    (carry ? kCarry : 0) | (overflow ? kOverflow : 0);
}

bool ArmRegisters::data_processing(std::uint32_t instruction) {
  const unsigned operation = (instruction >> 21) & 15;
  const unsigned base = (instruction >> 16) & 15;
  const unsigned destination = (instruction >> 12) & 15;
  const bool immediate = (instruction & kImmediate) != 0;
  const bool late = !immediate && (instruction & kRegisterShift) != 0;
  const bool carry_in = (psr() & kCarry) != 0;
  const auto second =
      immediate ? shift(instruction & 255, 3, (instruction >> 7) & 30, true, carry_in) : shifted(instruction);
  auto left = base == kPc ? ahead(late ? 12 : 8) : reg(base);
  auto right = second.value;
  bool carry = second.carry;
  bool overflow = (psr() & kOverflow) != 0;
  std::uint32_t result = 0;
  switch (operation) {
  case 0:
  case 8:
    result = left & right;
    break; // AND, TST
  case 1:
  case 9:
    result = left ^ right;
    break; // EOR, TEQ
  case 12:
    result = left | right;
    break; // ORR
  case 13:
    result = right;
    break; // MOV
  case 14:
    result = left & ~right;
    break; // BIC
  case 15:
    result = ~right;
    break; // MVN
  default: {
    if (operation == 3 || operation == 7) { // RSB, RSC
      std::swap(left, right);
    }
    // Subtraction adds the complement and C (one without a borrow).
    const bool subtract = operation != 4 && operation != 5 && operation != 11;
    const bool extra = operation >= 5 && operation <= 7 ? carry_in : subtract;
    if (subtract) {
      right = ~right;
    }
    const auto sum = static_cast<std::uint64_t>(left) + right + extra;
    result = static_cast<std::uint32_t>(sum);
    carry = (sum >> 32) != 0;
    overflow = ((left ^ result) & (right ^ result) & kNegative) != 0;
    break;
  }
  }
  if ((instruction & kSetFlags) != 0) {
    if (destination == kPc) {
      status(result); // TEQP and friends replace only the writable status bits (p. 2-34).
    } else {
      flags(result, carry, overflow);
    }
  }
  if (operation >= 8 && operation <= 11) {
    return false;
  }
  if (destination == kPc) {
    registers_[kPc] = psr() | (result & kProgram);
    return true;
  }
  reg(destination) = result;
  return false;
}

unsigned ArmRegisters::multiply(std::uint32_t instruction) {
  const unsigned destination = (instruction >> 16) & 15;
  const unsigned source = instruction & 15;
  const auto multiplier = operand((instruction >> 8) & 15);
  // VLSI p. 2-36. Rd is the partial product, so MUL Rd,Rd,Rs reads zero.
  auto result = source == destination ? 0u : operand(source) * multiplier;
  if ((instruction & (1 << 21)) != 0) { // MLA
    result += operand((instruction >> 12) & 15);
  }
  if (destination != kPc) {
    reg(destination) = result;
  }
  if ((instruction & kSetFlags) != 0) {
    flags(result, (psr() & kCarry) != 0, (psr() & kOverflow) != 0);
  }
  // Table 21. One Booth step for 0..1, two for 2..7, up to sixteen.
  return std::min(16u, 1u + static_cast<unsigned>(std::bit_width(multiplier)) / 2);
}

void ArmRegisters::save_registers(emu::StateArchive& archive) {
  archive.sync_array("Registers", std::span(registers_));
  archive.sync_array("Pipeline", std::span(pipeline_));
  archive.sync_array("PrefetchAborts", std::span(faults_));
  archive.sync("Sequential", sequential_);
}

bool ArmCache::transfer(std::uint32_t instruction, std::uint32_t& value) {
  constexpr unsigned kRegisterTransfer = 0x0e000f10;
  constexpr unsigned kRead = 1u << 20;
  constexpr unsigned kIdentity = 0x41560300; // VL86C020 revision 0, p. 3-46
  if ((instruction & 0x0fe00fff) != kRegisterTransfer) {
    return false;
  }
  const unsigned index = (instruction >> 16) & 15;
  const bool read = (instruction & kRead) != 0;
  if (index == 0 && read) {
    value = kIdentity;
    return true;
  }
  if (index == 1 && !read) {
    tags_.fill(0);
    return true;
  }
  std::uint32_t* registers[] = {&control_, &cacheable_, &updateable_, &disruptive_};
  if (index < 2 || index > 5) {
    return false;
  }
  auto& target = *registers[index - 2];
  if (read) {
    value = target;
  } else {
    target = index == 2 ? value & (kEnable | kShared | kMonitor) : value;
  }
  return true;
}

ArmCache::Line* ArmCache::find(std::uint32_t address, bool user) {
  // A privileged fill cannot establish user read permission. Recheck
  // through the memory manager on the first user access.
  const auto mask = !user && (control_ & kShared) != 0 ? ~kUser : ~0u;
  const auto tag = (address & ~15u) | kValid | (user ? kUser : 0);
  const auto start = first(address);
  for (unsigned i = start; i < start + kWays; ++i) {
    if ((tags_[i] & mask) == tag) {
      return &lines_[i];
    }
  }
  return nullptr;
}

void ArmCache::install(std::uint32_t address, bool user, const Line& data) {
  // The manual specifies pseudo-random replacement but no generator.
  replacement_ = replacement_ * 1664525u + 1013904223u;
  auto slot = first(address) + (replacement_ >> 26);
  if (user && (control_ & kShared) != 0) {
    if (auto* existing = find(address, false)) {
      slot = static_cast<unsigned>(existing - lines_.data());
    }
  }
  tags_[slot] = (address & ~15u) | kValid | (user ? kUser : 0);
  lines_[slot] = data;
}

void ArmCache::written(std::uint32_t address, std::uint32_t value, bool byte, bool user) {
  if ((disruptive_ & region(address)) != 0) {
    tags_.fill(0);
  } else if ((updateable_ & region(address)) != 0) {
    if (auto* line = find(address, user && (control_ & kShared) == 0)) {
      auto& word = (*line)[(address >> 2) & 3];
      const auto shift = (address & 3) * 8;
      word = byte ? (word & ~(255u << shift)) | ((value & 255) << shift) : value;
    }
  }
}

void ArmCache::sync_state(emu::StateArchive& archive) {
  archive.sync("Control", control_);
  archive.sync("Cacheable", cacheable_);
  archive.sync("Updateable", updateable_);
  archive.sync("Disruptive", disruptive_);
  archive.sync("Replacement", replacement_);
  archive.sync_array("Tags", std::span(tags_));
  for (auto& line : lines_) {
    archive.sync_array("Line", std::span(line));
  }
}

} // namespace vitrine::devices
