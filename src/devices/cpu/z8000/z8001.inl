// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/devices/cpu/z8000/z8000.cpp and z8000ops.hxx (BSD-3-Clause, copyright-holders Juergen
//               Buchmueller, Ernesto Corvi)

#pragma once

#include <bit>
#include <type_traits>

namespace vitrine::devices {

// ---- time, interrupts and traps ----

template <class Link>
void Z8001<Link>::reset() {
  constexpr int kResetCycles = 14; // three reads and a few clocks before them
  cycles_ += kResetCycles;
  halted_ = false;
  repeating_ = false;
  nmi_pending_ = false;
  multi_micro_out_ = false;
  refresh_ &= 0x7FFF;
  set_fcw(link_.read_word(Z8000Space::Program, 2));
  program_segment_ = link_.read_word(Z8000Space::Program, 4) & 0xFF00;
  program_offset_ = link_.read_word(Z8000Space::Program, 6);
}

template <class Link>
void Z8001<Link>::step() {
  if (take_interrupt()) {
    return;
  }
  if (halted_) {
    cycles_ += 3;
    return;
  }
  resumed_ = repeating_;
  repeating_ = false;
  link_.instruction(program_counter());
  opcode_ = fetch_word();
  execute();
}

template <class Link>
bool Z8001<Link>::take_interrupt() {
  // The manual gives no time for these. A system call takes 39 clocks; the acknowledgement's bus cycle is longer by
  // seven than an ordinary one, by the manual's drawing of it.
  constexpr int kInterruptCycles = 46;
  Entry entry{};
  Z8000Acknowledge which{};
  if (nmi_pending_) {
    nmi_pending_ = false;
    entry = kNonMaskable;
    which = Z8000Acknowledge::NonMaskable;
  } else if (segment_trap_line_) {
    entry = kSegmentTrap;
    which = Z8000Acknowledge::SegmentTrap;
  } else if (vectored_line_ && flag(kVectoredEnable)) {
    entry = kVectored;
    which = Z8000Acknowledge::Vectored;
  } else if (non_vectored_line_ && flag(kNonVectoredEnable)) {
    entry = kNonVectored;
    which = Z8000Acknowledge::NonVectored;
  } else {
    return false;
  }
  halted_ = false;
  repeating_ = false;
  cycles_ += kInterruptCycles;
  enter(entry, link_.acknowledge(which));
  return true;
}

// Saves the program counter, the FCW and an identifier on the system's stack, and takes a new FCW and program counter
// from the program status area. A vectored interrupt has one FCW and a table of program counters.
template <class Link>
void Z8001<Link>::enter(Entry entry, std::uint16_t identifier) {
  const std::uint16_t old_fcw = fcw_;
  set_fcw(static_cast<std::uint16_t>(old_fcw | kSystem | kSegmented));
  push_program_counter();
  push<std::uint16_t>(kSegmentedStack, old_fcw);
  push<std::uint16_t>(kSegmentedStack, identifier);
  const std::uint32_t area = address_in(program_status_segment_, program_status_offset_);
  const unsigned counter = entry == kVectored ? kVectorTable + 2U * (identifier & 0xFFU) : entry + 4U;
  const auto new_fcw = read<std::uint16_t>({Z8000Space::Data, offset_by(area, entry + 2U)});
  const auto target = read<std::uint32_t>({Z8000Space::Data, offset_by(area, counter)});
  set_long_program_counter(target);
  set_fcw(new_fcw);
}

template <class Link>
bool Z8001<Link>::privileged() {
  if (system_mode()) {
    return true;
  }
  cycles_ += kTrapCycles;
  enter(kPrivilegedInstruction, opcode_);
  return false;
}

// ---- addresses, memory and ports ----

template <class Link>
typename Z8001<Link>::ProgramAddress Z8001<Link>::fetch_address() {
  const std::uint16_t first = fetch_word();
  if (!segmented()) {
    return {program_segment_, first, false};
  }
  if ((first & 0x8000) != 0) {
    return {first, fetch_word(), true};
  }
  return {first, static_cast<std::uint16_t>(first & 0x00FF), false};
}

template <class Link>
typename Z8001<Link>::ProgramAddress Z8001<Link>::fetch_operand_address(unsigned index) {
  const auto address = fetch_address();
  if (address.is_long) {
    cycles_ += index != 0 ? 4 : 3;
  } else if (index != 0 || segmented()) {
    cycles_ += 1;
  }
  return address;
}

template <class Link>
typename Z8001<Link>::Operand Z8001<Link>::memory_operand(unsigned mode, unsigned index, int indirect_cycles,
                                                         int direct_cycles) {
  if (mode == kIndirect) {
    cycles_ += indirect_cycles;
    return register_operand(index);
  }
  cycles_ += direct_cycles;
  const auto address = fetch_operand_address(index);
  const std::uint16_t displacement = index != 0 ? word_register(index) : std::uint16_t{0};
  return {Z8000Space::Data, offset_by(address_in(address.segment_word, address.offset), displacement)};
}

template <class Link>
template <class Value>
Value Z8001<Link>::read(const Operand& operand) {
  if constexpr (sizeof(Value) == 1) {
    return link_.read_byte(operand.space, operand.address);
  } else {
    const std::uint32_t address = operand.address & ~1U;
    const std::uint16_t first = link_.read_word(operand.space, address);
    if constexpr (sizeof(Value) == 2) {
      return first;
    } else {
      return static_cast<std::uint32_t>(first) << 16 | link_.read_word(operand.space, offset_by(address, 2));
    }
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::write(const Operand& operand, Value value) {
  if constexpr (sizeof(Value) == 1) {
    link_.write_byte(operand.space, operand.address, value);
  } else {
    const std::uint32_t address = operand.address & ~1U;
    if constexpr (sizeof(Value) == 2) {
      link_.write_word(operand.space, address, value);
    } else {
      link_.write_word(operand.space, address, static_cast<std::uint16_t>(value >> 16));
      link_.write_word(operand.space, offset_by(address, 2), static_cast<std::uint16_t>(value));
    }
  }
}

// A word at an odd port has its bytes exchanged (measured).
template <class Link>
template <class Value>
Value Z8001<Link>::input(std::uint16_t port, bool special) {
  if constexpr (sizeof(Value) == 1) {
    return link_.input_byte(port, special);
  } else {
    const std::uint16_t value = link_.input_word(static_cast<std::uint16_t>(port & 0xFFFE), special);
    return (port & 1) != 0 ? std::rotl(value, 8) : value;
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::output(std::uint16_t port, bool special, Value value) {
  if constexpr (sizeof(Value) == 1) {
    link_.output_byte(port, special, value);
  } else {
    link_.output_word(static_cast<std::uint16_t>(port & 0xFFFE), special,
                      (port & 1) != 0 ? std::rotl(value, 8) : value);
  }
}

template <class Link>
template <class Value>
Value Z8001<Link>::get(unsigned index) const {
  if constexpr (sizeof(Value) == 1) {
    return byte_register(index);
  } else if constexpr (sizeof(Value) == 2) {
    return word_register(index);
  } else {
    return long_register(index);
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::set(unsigned index, Value value) {
  if constexpr (sizeof(Value) == 1) {
    set_byte_register(index, value);
  } else if constexpr (sizeof(Value) == 2) {
    set_word_register(index, value);
  } else {
    set_long_register(index, value);
  }
}

// An odd stack pointer becomes even on the way (measured).
template <class Link>
template <class Value>
void Z8001<Link>::push(unsigned index, Value value) {
  const unsigned offset = segmented() ? index | 1 : index;
  step_register(index, -static_cast<int>(sizeof(Value)) - (word_register(offset) & 1));
  write<Value>(register_operand(index), value);
}

template <class Link>
template <class Value>
Value Z8001<Link>::pop(unsigned index) {
  const unsigned offset = segmented() ? index | 1 : index;
  const Value value = read<Value>(register_operand(index));
  step_register(index, static_cast<int>(sizeof(Value)) - (word_register(offset) & 1));
  return value;
}

template <class Link>
void Z8001<Link>::push_program_counter() {
  if (segmented()) {
    push<std::uint32_t>(kSegmentedStack, static_cast<std::uint32_t>(program_segment_) << 16 | program_offset_);
  } else {
    push<std::uint16_t>(kNormalStack, program_offset_);
  }
}

template <class Link>
void Z8001<Link>::pop_program_counter() {
  if (segmented()) {
    set_long_program_counter(pop<std::uint32_t>(kSegmentedStack));
  } else {
    program_offset_ = pop<std::uint16_t>(kNormalStack);
  }
}

template <class Link>
void Z8001<Link>::jump_to_register(unsigned index) {
  if (segmented()) {
    set_long_program_counter(long_register(index));
  } else {
    program_offset_ = word_register(index);
  }
}

template <class Link>
void Z8001<Link>::jump_to(const ProgramAddress& address, std::uint16_t index) {
  if (segmented()) {
    program_segment_ = address.segment_word & 0xFF00;
  }
  program_offset_ = static_cast<std::uint16_t>(address.offset + index);
}

// ---- instructions ----

template <class Link>
void Z8001<Link>::execute() {
  const unsigned mode = opcode_ >> 14;
  if (mode == 3) {
    execute_short();
  } else if ((opcode_ & 0x3000) != 0x3000) {
    execute_common(mode);
  } else if (mode == kIndirect) {
    execute_indirect_only();
  } else if (mode == kDirect) {
    execute_direct_only();
  } else {
    execute_register_only();
  }
}

// The instructions that have the memory and register modes in the opcode's top bits.
template <class Link>
void Z8001<Link>::execute_common(unsigned mode) {
  const unsigned operation = (opcode_ >> 8) & 0x3F;
  switch (operation) {
  case 0x00:
  case 0x02:
  case 0x04:
  case 0x06:
  case 0x08:
  case 0x0A:
  case 0x20: arithmetic<std::uint8_t>(operation, mode); break;
  case 0x01:
  case 0x03:
  case 0x05:
  case 0x07:
  case 0x09:
  case 0x0B:
  case 0x21: arithmetic<std::uint16_t>(operation, mode); break;
  case 0x0C: single_operand<std::uint8_t>(mode); break;
  case 0x0D: single_operand<std::uint16_t>(mode); break;
  case 0x0E:
  case 0x0F: extended_instruction(); break;
  case 0x10:
  case 0x12:
  case 0x14:
  case 0x16:
  case 0x18:
  case 0x19:
  case 0x1A:
  case 0x1B: long_operation(operation, mode); break;
  case 0x11: push_operation<std::uint32_t>(mode); break;
  case 0x13: push_operation<std::uint16_t>(mode); break;
  case 0x15: pop_operation<std::uint32_t>(mode); break;
  case 0x17: pop_operation<std::uint16_t>(mode); break;
  case 0x1C: multiple_operation(mode); break;
  case 0x1D: // LDL to memory
    if (mode == kRegister) {
      cycles_ += kReservedCycles;
    } else {
      const auto operand = memory_operand(mode, high_field(), 11, 14);
      write<std::uint32_t>(operand, long_register(low_field()));
    }
    break;
  case 0x1E: jump_operation(mode); break;
  case 0x1F: call_operation(mode); break;
  case 0x22:
  case 0x24:
  case 0x26: bit_operation<std::uint8_t>(operation, mode); break;
  case 0x23:
  case 0x25:
  case 0x27: bit_operation<std::uint16_t>(operation, mode); break;
  case 0x28: count_operation<std::uint8_t>(false, mode); break;
  case 0x29: count_operation<std::uint16_t>(false, mode); break;
  case 0x2A: count_operation<std::uint8_t>(true, mode); break;
  case 0x2B: count_operation<std::uint16_t>(true, mode); break;
  case 0x2C: exchange<std::uint8_t>(mode); break;
  case 0x2D: exchange<std::uint16_t>(mode); break;
  case 0x2E: store_or_test<std::uint8_t>(mode); break;
  default: store_or_test<std::uint16_t>(mode); break; // 2F
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::arithmetic(unsigned operation, unsigned mode) {
  const unsigned destination = low_field();
  const bool load = (operation & 0x20) != 0;
  Value value{};
  if (mode == kRegister) {
    cycles_ += load ? 3 : 4;
    value = get<Value>(high_field());
  } else if (mode == kIndirect && high_field() == 0) {
    cycles_ += 7;
    value = static_cast<Value>(fetch_word());
  } else {
    value = read<Value>(memory_operand(mode, high_field(), 7, 9));
  }
  if (load) {
    set<Value>(destination, value);
    return;
  }
  const Value old = get<Value>(destination);
  switch (operation >> 1) {
  case 0: set<Value>(destination, add<Value>(old, value)); break;
  case 1: set<Value>(destination, subtract<Value>(old, value)); break;
  case 2: set<Value>(destination, logical<Value>(static_cast<Value>(old | value))); break;
  case 3: set<Value>(destination, logical<Value>(static_cast<Value>(old & value))); break;
  case 4: set<Value>(destination, logical<Value>(static_cast<Value>(old ^ value))); break;
  default: compare<Value>(old, value); break;
  }
}

// CPL, SUBL, LDL, ADDL, and the multiplications and divisions.
template <class Link>
void Z8001<Link>::long_operation(unsigned operation, unsigned mode) {
  struct Clocks {
    int register_mode;
    int indirect; // and for an immediate operand
    int direct;
  };
  static constexpr Clocks kSums = {8, 14, 15};
  static constexpr Clocks kLoad = {5, 11, 12};
  static constexpr Clocks kMultiplyLong = {282, 282, 283};
  static constexpr Clocks kMultiply = {70, 70, 71};
  static constexpr Clocks kDivideLong = {744, 744, 745};
  static constexpr Clocks kDivide = {107, 107, 108};
  const Clocks& clocks = operation == 0x14   ? kLoad
                         : operation == 0x18 ? kMultiplyLong
                         : operation == 0x19 ? kMultiply
                         : operation == 0x1A ? kDivideLong
                         : operation == 0x1B ? kDivide
                                             : kSums;
  const bool word_source = operation == 0x19 || operation == 0x1B;
  const unsigned destination = low_field();
  std::uint32_t value = 0;
  if (mode == kRegister) {
    cycles_ += clocks.register_mode;
    value = word_source ? word_register(high_field()) : long_register(high_field());
  } else if (mode == kIndirect && high_field() == 0) {
    cycles_ += clocks.indirect;
    value = word_source ? fetch_word() : fetch_long();
  } else {
    const auto operand = memory_operand(mode, high_field(), clocks.indirect, clocks.direct);
    value = word_source ? read<std::uint16_t>(operand) : read<std::uint32_t>(operand);
  }
  switch (operation) {
  case 0x10: compare<std::uint32_t>(long_register(destination), value); break;
  case 0x12:
    set_long_register(destination, subtract<std::uint32_t>(long_register(destination), value));
    break;
  case 0x14: set_long_register(destination, value); break;
  case 0x16:
    set_long_register(destination, add<std::uint32_t>(long_register(destination), value));
    break;
  case 0x18: {
    const auto left = static_cast<std::uint32_t>(quad_register(destination));
    if (value == 0) {
      cycles_ -= 282 - 30;
    } else { // seven for each one bit in the multiplicand's magnitude
      cycles_ += 7 * std::popcount((left & 0x8000'0000) != 0 ? 0U - left : left);
    }
    set_quad_register(destination, multiply(left, value));
    break;
  }
  case 0x19:
    if (value == 0) {
      cycles_ -= 70 - 18;
    }
    set_long_register(destination, multiply(static_cast<std::uint16_t>(long_register(destination)),
                                            static_cast<std::uint16_t>(value)));
    break;
  case 0x1A: set_quad_register(destination, divide(quad_register(destination), value)); break;
  default:
    set_long_register(destination, divide(long_register(destination), static_cast<std::uint16_t>(value)));
    break;
  }
}

// COM, NEG, TEST, TSET, CLR, and CP, LD and PUSH with an immediate operand; for registers the flags as well.
template <class Link>
template <class Value>
void Z8001<Link>::single_operand(unsigned mode) {
  const unsigned operation = low_field();
  const unsigned index = high_field();
  if (mode == kRegister) {
    cycles_ += 7;
    const Value old = get<Value>(index);
    switch (operation) {
    case 0: set<Value>(index, logical<Value>(static_cast<Value>(~old))); break;
    case 2: set<Value>(index, negate<Value>(old)); break;
    case 4: logical<Value>(old); break;
    case 6:
      set_flag(kSign, (old >> (8 * sizeof(Value) - 1)) != 0);
      set<Value>(index, static_cast<Value>(~Value{0}));
      break;
    case 8: set<Value>(index, Value{0}); break;
    default: flag_operation<Value>(operation, index); break;
    }
    return;
  }
  if (mode == kIndirect && index == 0) {
    cycles_ += kReservedCycles;
    return;
  }
  switch (operation) {
  case 0:
  case 2: {
    const auto operand = memory_operand(mode, index, 12, 15);
    const Value old = read<Value>(operand);
    const Value result = operation == 0 ? logical<Value>(static_cast<Value>(~old))
                                        : negate<Value>(old);
    write<Value>(operand, result);
    break;
  }
  case 1: {
    const auto operand = memory_operand(mode, index, 11, 14);
    const auto value = static_cast<Value>(fetch_word());
    compare<Value>(read<Value>(operand), value);
    break;
  }
  case 4: logical<Value>(read<Value>(memory_operand(mode, index, 8, 11))); break;
  case 5: {
    const auto operand = memory_operand(mode, index, 11, 14);
    write<Value>(operand, static_cast<Value>(fetch_word()));
    break;
  }
  case 6: {
    const auto operand = memory_operand(mode, index, 11, 14);
    set_flag(kSign, (read<Value>(operand) >> (8 * sizeof(Value) - 1)) != 0);
    write<Value>(operand, static_cast<Value>(~Value{0}));
    break;
  }
  case 8: write<Value>(memory_operand(mode, index, 8, 11), Value{0}); break;
  case 9:
    if constexpr (sizeof(Value) == 2) {
      if (mode == kIndirect) {
        cycles_ += 12;
        push<std::uint16_t>(index, fetch_word());
        break;
      }
    }
    [[fallthrough]];
  default: cycles_ += kReservedCycles; break;
  }
}

// What else is among the one-operand instructions for registers: LDCTLB of the flags, and SETFLG, RESFLG, COMFLG, NOP.
template <class Link>
template <class Value>
void Z8001<Link>::flag_operation(unsigned operation, unsigned index) {
  constexpr std::uint16_t kFlags = 0x00FC;
  const std::uint16_t chosen = opcode_ & 0x00F0; // C, Z, S and P/V as they are in the FCW
  if constexpr (sizeof(Value) == 1) {
    if (operation == 1) {
      set_byte_register(index, static_cast<std::uint8_t>(fcw_ & kFlags));
    } else if (operation == 9) {
      fcw_ = static_cast<std::uint16_t>((fcw_ & ~kFlags) | (byte_register(index) & kFlags));
    }
  } else if (operation == 1) {
    fcw_ |= chosen;
  } else if (operation == 3) {
    fcw_ &= static_cast<std::uint16_t>(~chosen);
  } else if (operation == 5) {
    fcw_ ^= static_cast<std::uint16_t>(chosen | kHalfCarry); // H turns over too (measured)
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::push_operation(unsigned mode) {
  constexpr bool kLong = sizeof(Value) == 4;
  Value value{};
  if (mode == kRegister) {
    cycles_ += kLong ? 12 : 9;
    value = get<Value>(low_field());
  } else {
    if (mode == kDirect && low_field() == 0 && segmented()) {
      cycles_ -= 1; // this one's segmented address costs one less than others'
    }
    value = read<Value>(memory_operand(mode, low_field(), kLong ? 20 : 13, kLong ? 21 : 14));
  }
  push<Value>(high_field(), value);
}

template <class Link>
template <class Value>
void Z8001<Link>::pop_operation(unsigned mode) {
  constexpr bool kLong = sizeof(Value) == 4;
  if (mode == kRegister) {
    cycles_ += kLong ? 12 : 8;
    const Value value = pop<Value>(high_field());
    set<Value>(low_field(), value);
  } else if (mode == kIndirect) {
    cycles_ += kLong ? 19 : 12;
    const Value value = pop<Value>(high_field());
    write<Value>(register_operand(low_field()), value);
  } else {
    if (low_field() == 0 && segmented()) {
      cycles_ -= 1; // as for a push
    }
    const auto operand = memory_operand(mode, low_field(), 0, kLong ? 23 : 16);
    write<Value>(operand, pop<Value>(high_field()));
  }
}

// TESTL, and LDM, which moves up to 16 registers.
template <class Link>
void Z8001<Link>::multiple_operation(unsigned mode) {
  const unsigned operation = low_field();
  if (mode == kRegister) {
    cycles_ += 13;
    logical<std::uint32_t>(long_register(high_field()));
    return;
  }
  if (operation == 8) {
    logical<std::uint32_t>(read<std::uint32_t>(memory_operand(mode, high_field(), 13, 16)));
    return;
  }
  if (operation != 1 && operation != 9) {
    cycles_ += kReservedCycles;
    return;
  }
  const unsigned fields = fetch_word();
  const unsigned count = (fields & 15) + 1;
  auto operand = memory_operand(mode, high_field(), 11, 14);
  cycles_ += 3 * static_cast<int>(count);
  for (unsigned i = 0; i < count; ++i) {
    const unsigned index = ((fields >> 8) + i) & 15;
    if (operation == 1) {
      set_word_register(index, read<std::uint16_t>(operand));
    } else {
      write<std::uint16_t>(operand, word_register(index));
    }
    operand.address = offset_by(operand.address, 2);
  }
}

template <class Link>
void Z8001<Link>::extended_instruction() {
  if (flag(kExtendedUnit)) {
    cycles_ += kReservedCycles;
    return;
  }
  cycles_ += kTrapCycles;
  enter(kExtendedInstruction, opcode_);
}

// JP, and RET where the register mode would be.
template <class Link>
void Z8001<Link>::jump_operation(unsigned mode) {
  const bool taken = condition(low_field());
  if (mode == kDirect) {
    cycles_ += 7;
    const unsigned index = high_field();
    const auto address = fetch_operand_address(index);
    if (taken) {
      jump_to(address, index != 0 ? word_register(index) : std::uint16_t{0});
    }
  } else if (!taken) {
    cycles_ += 7;
  } else if (mode == kIndirect) {
    cycles_ += segmented() ? 15 : 10;
    jump_to_register(high_field());
  } else {
    cycles_ += segmented() ? 13 : 10;
    pop_program_counter();
  }
}

template <class Link>
void Z8001<Link>::call_operation(unsigned mode) {
  if (mode == kRegister) {
    cycles_ += kReservedCycles;
  } else if (mode == kIndirect) {
    cycles_ += segmented() ? 15 : 10;
    push_program_counter();
    jump_to_register(high_field());
  } else {
    cycles_ += segmented() ? 17 : 12;
    const unsigned index = high_field();
    const auto address = fetch_operand_address(index);
    const std::uint16_t displacement = index != 0 ? word_register(index) : std::uint16_t{0};
    push_program_counter();
    jump_to(address, displacement);
  }
}

// RES, SET and BIT; the bit's number is in the opcode, or for a register in another register.
template <class Link>
template <class Value>
void Z8001<Link>::bit_operation(unsigned operation, unsigned mode) {
  const unsigned kind = (operation >> 1) & 3; // 1 RES, 2 SET, 3 BIT
  constexpr unsigned kBitMask = 8 * sizeof(Value) - 1;
  const bool dynamic = mode == kIndirect && high_field() == 0;
  const unsigned number = (dynamic ? word_register(low_field()) : low_field()) & kBitMask;
  const auto bit = static_cast<Value>(1U << number);
  const auto changed = [kind, bit](Value value) {
    return static_cast<Value>(kind == 1 ? value & ~bit : value | bit);
  };
  if (dynamic || mode == kRegister) {
    cycles_ += dynamic ? 10 : 4;
    const unsigned index = dynamic ? (fetch_word() >> 8) & 15U : high_field();
    const Value old = get<Value>(index);
    if (kind == 3) {
      set_flag(kZero, (old & bit) == 0);
    } else {
      set<Value>(index, changed(old));
    }
    return;
  }
  const auto operand = memory_operand(mode, high_field(), kind == 3 ? 8 : 11, kind == 3 ? 10 : 13);
  const Value old = read<Value>(operand);
  if (kind == 3) {
    set_flag(kZero, (old & bit) == 0);
  } else {
    write<Value>(operand, changed(old));
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::count_operation(bool down, unsigned mode) {
  const unsigned amount = low_field() + 1;
  const unsigned index = high_field();
  const auto counted = [this, down, amount](Value value) {
    return down ? decrement<Value>(value, amount) : increment<Value>(value, amount);
  };
  if (mode == kRegister) {
    cycles_ += 4;
    set<Value>(index, counted(get<Value>(index)));
  } else if (mode == kIndirect && index == 0) {
    cycles_ += kReservedCycles;
  } else {
    const auto operand = memory_operand(mode, index, 11, 13);
    write<Value>(operand, counted(read<Value>(operand)));
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::exchange(unsigned mode) {
  const unsigned index = low_field();
  const Value old = get<Value>(index);
  if (mode == kRegister) {
    cycles_ += 6;
    set<Value>(index, get<Value>(high_field()));
    set<Value>(high_field(), old);
  } else if (mode == kIndirect && high_field() == 0) {
    cycles_ += kReservedCycles;
  } else {
    const auto operand = memory_operand(mode, high_field(), 12, 15);
    const Value value = read<Value>(operand);
    write<Value>(operand, old);
    set<Value>(index, value);
  }
}

// LD to memory, and TCC where the register mode would be: it sets bit 0 if its condition is met, and never clears it.
template <class Link>
template <class Value>
void Z8001<Link>::store_or_test(unsigned mode) {
  if (mode == kRegister) {
    cycles_ += 5;
    if (condition(low_field())) {
      set<Value>(high_field(), static_cast<Value>(get<Value>(high_field()) | 1));
    }
  } else if (mode == kIndirect && high_field() == 0) {
    cycles_ += kReservedCycles;
  } else {
    const auto operand = memory_operand(mode, high_field(), 8, 11);
    write<Value>(operand, get<Value>(low_field()));
  }
}

// 30 to 3F: base address and relative addressing, LDPS and the ports.
template <class Link>
void Z8001<Link>::execute_indirect_only() {
  switch ((opcode_ >> 8) & 15) {
  case 0x0: load_based<std::uint8_t>(false, false); break;
  case 0x1: load_based<std::uint16_t>(false, false); break;
  case 0x2: load_based<std::uint8_t>(false, true); break;
  case 0x3: load_based<std::uint16_t>(false, true); break;
  case 0x4: load_address(false); break;
  case 0x5: load_based<std::uint32_t>(false, false); break;
  case 0x7: load_based<std::uint32_t>(false, true); break;
  case 0x9:
    if (privileged()) {
      cycles_ += segmented() ? 16 : 12;
      load_program_status(register_operand(high_field()));
    }
    break;
  case 0xA: port_operation<std::uint8_t>(); break;
  case 0xB: port_operation<std::uint16_t>(); break;
  case 0xC:
    if (privileged()) {
      cycles_ += 10;
      set_byte_register(low_field(), input<std::uint8_t>(word_register(high_field()), false));
    }
    break;
  case 0xD:
    if (privileged()) {
      cycles_ += 10;
      set_word_register(low_field(), input<std::uint16_t>(word_register(high_field()), false));
    }
    break;
  case 0xE:
    if (privileged()) {
      cycles_ += 10;
      output<std::uint8_t>(word_register(high_field()), false, byte_register(low_field()));
    }
    break;
  case 0xF:
    if (privileged()) {
      cycles_ += 10;
      output<std::uint16_t>(word_register(high_field()), false, word_register(low_field()));
    }
    break;
  case 0x6:
    if ((opcode_ & 0xFF) == 0) { // BPT, as MAME has it: the manual doesn't list it
      cycles_ += kTrapCycles;
      enter(kPrivilegedInstruction, opcode_);
      break;
    }
    [[fallthrough]];
  default: cycles_ += kReservedCycles; break; // 36 and 38
  }
}

// 70 to 7F: base index addressing, LDA, and most of the control instructions.
template <class Link>
void Z8001<Link>::execute_direct_only() {
  switch ((opcode_ >> 8) & 15) {
  case 0x0: load_based<std::uint8_t>(true, false); break;
  case 0x1: load_based<std::uint16_t>(true, false); break;
  case 0x2: load_based<std::uint8_t>(true, true); break;
  case 0x3: load_based<std::uint16_t>(true, true); break;
  case 0x4: load_address(true); break;
  case 0x5: load_based<std::uint32_t>(true, false); break;
  case 0x6: { // LDA of an address; its first word is loaded as it stands
    cycles_ += 12;
    const unsigned index = high_field();
    const auto address = fetch_operand_address(index);
    const auto offset =
        static_cast<std::uint16_t>(address.offset + (index != 0 ? word_register(index) : std::uint16_t{0}));
    if (segmented()) {
      set_long_register(low_field(), static_cast<std::uint32_t>(address.segment_word) << 16 | offset);
    } else {
      set_word_register(low_field(), offset);
    }
    break;
  }
  case 0x7: load_based<std::uint32_t>(true, true); break;
  case 0x9:
    if (privileged()) {
      load_program_status(memory_operand(kDirect, high_field(), 0, segmented() ? 19 : 16));
    }
    break;
  case 0xA:
    if (privileged()) {
      cycles_ += 8;
      halted_ = true;
    }
    break;
  case 0xB:
    if (privileged()) {
      if ((opcode_ & 0xFF) == 0) { // IRET
        cycles_ += segmented() ? 16 : 13;
        pop<std::uint16_t>(stack_register());
        const auto new_fcw = pop<std::uint16_t>(stack_register());
        pop_program_counter();
        set_fcw(new_fcw);
      } else {
        multi_micro_operation();
      }
    }
    break;
  case 0xC: // DI and EI: a zero in bit 1 or bit 0 is an interrupt they are for
    if (privileged()) {
      cycles_ += 7;
      const auto enables = static_cast<std::uint16_t>((~opcode_ & 3) << 11);
      set_fcw(static_cast<std::uint16_t>((opcode_ & 4) != 0 ? fcw_ | enables : fcw_ & ~enables));
    }
    break;
  case 0xD:
    if (privileged()) {
      control_operation();
    }
    break;
  case 0xF:
    cycles_ += kTrapCycles;
    enter(kSystemCall, opcode_);
    break;
  default: cycles_ += kReservedCycles; break; // 78 and 7E
  }
}

// B0 to BF.
template <class Link>
void Z8001<Link>::execute_register_only() {
  const unsigned source = high_field();
  const unsigned destination = low_field();
  switch ((opcode_ >> 8) & 15) {
  case 0x0:
    cycles_ += 5;
    set_byte_register(source, decimal_adjust(byte_register(source)));
    break;
  case 0x1: // EXTS
    cycles_ += 11;
    if (destination == 0) {
      set_word_register(source, static_cast<std::uint16_t>(static_cast<std::int8_t>(word_register(source) & 0xFF)));
    } else if (destination == 10) {
      const auto low = static_cast<std::int16_t>(long_register(source) & 0xFFFF);
      set_long_register(source, static_cast<std::uint32_t>(std::int32_t{low}));
    } else if (destination == 7) {
      const auto low = static_cast<std::int32_t>(quad_register(source) & 0xFFFF'FFFF);
      set_quad_register(source, static_cast<std::uint64_t>(std::int64_t{low}));
    }
    break;
  case 0x2: shift_operation<std::uint8_t>(); break;
  case 0x3: shift_operation<std::uint16_t>(); break;
  case 0x4:
    cycles_ += 5;
    set_byte_register(destination, add<std::uint8_t>(byte_register(destination), byte_register(source),
                                                                    flag(kCarry)));
    break;
  case 0x5:
    cycles_ += 5;
    set_word_register(destination, add<std::uint16_t>(word_register(destination), word_register(source),
                                                                     flag(kCarry)));
    break;
  case 0x6:
    cycles_ += 5;
    set_byte_register(destination, subtract<std::uint8_t>(byte_register(destination),
                                                                         byte_register(source), flag(kCarry)));
    break;
  case 0x7:
    cycles_ += 5;
    set_word_register(destination, subtract<std::uint16_t>(word_register(destination),
                                                                          word_register(source), flag(kCarry)));
    break;
  case 0x8: translate_operation(); break;
  case 0xA: block_operation<std::uint8_t>(); break;
  case 0xB: block_operation<std::uint16_t>(); break;
  case 0xC:   // RRDB
  case 0xE: { // RLDB: digits turn through one register and the low half of the other
    cycles_ += 9;
    const std::uint8_t digits = byte_register(source);
    const std::uint8_t link = byte_register(destination);
    const bool right = ((opcode_ >> 8) & 15) == 0xC;
    set_byte_register(source, static_cast<std::uint8_t>(right ? digits >> 4 | link << 4 : digits << 4 | (link & 15)));
    const auto result = static_cast<std::uint8_t>((link & 0xF0) | (right ? digits & 15 : digits >> 4));
    set_byte_register(destination, result);
    set_flag(kZero, result == 0);
    set_flag(kSign, (result & 0x80) != 0);
    break;
  }
  case 0xD: // LDK
    cycles_ += 5;
    set_word_register(source, static_cast<std::uint16_t>(destination));
    break;
  default: cycles_ += kReservedCycles; break; // B9 and BF
  }
}

// C0 to FF: LDB of a constant, CALR, JR and DJNZ.
template <class Link>
void Z8001<Link>::execute_short() {
  const unsigned field = (opcode_ >> 8) & 15;
  switch ((opcode_ >> 12) & 3) {
  case 0:
    cycles_ += 5;
    set_byte_register(field, static_cast<std::uint8_t>(opcode_));
    break;
  case 1: {
    cycles_ += segmented() ? 15 : 10;
    push_program_counter();
    const int words = opcode_ & 0x0FFF;
    jump_relative(-2 * (words >= 0x0800 ? words - 0x1000 : words));
    break;
  }
  case 2:
    cycles_ += 6;
    if (condition(field)) {
      jump_relative(2 * static_cast<std::int8_t>(opcode_ & 0xFF));
    }
    break;
  default: {
    cycles_ += 11;
    bool more = false;
    if ((opcode_ & 0x80) != 0) {
      set_word_register(field, static_cast<std::uint16_t>(word_register(field) - 1));
      more = word_register(field) != 0;
    } else {
      set_byte_register(field, static_cast<std::uint8_t>(byte_register(field) - 1));
      more = byte_register(field) != 0;
    }
    if (more) {
      jump_relative(-2 * (opcode_ & 0x7F));
    }
    break;
  }
  }
}

// LD with a base address, and with no register LDR, relative to the program counter in program memory.
template <class Link>
template <class Value>
void Z8001<Link>::load_based(bool indexed, bool store) {
  cycles_ += sizeof(Value) == 4 ? 17 : 14;
  const unsigned base = high_field();
  const std::uint16_t extension = fetch_word();
  const std::uint16_t displacement = indexed ? word_register(extension >> 8) : extension;
  const bool relative = base == 0 && !indexed;
  const Operand operand = relative ? Operand{Z8000Space::Program, offset_by(program_counter(), displacement)}
                                   : based_operand(base, displacement);
  if (store) {
    write<Value>(operand, get<Value>(low_field()));
  } else {
    set<Value>(low_field(), read<Value>(operand));
  }
}

// LDA of the same addresses, and LDAR.
template <class Link>
void Z8001<Link>::load_address(bool indexed) {
  cycles_ += 15;
  const unsigned base = high_field();
  const std::uint16_t extension = fetch_word();
  const std::uint16_t displacement = indexed ? word_register(extension >> 8) : extension;
  const bool relative = base == 0 && !indexed;
  if (segmented()) {
    const std::uint32_t from =
        relative ? static_cast<std::uint32_t>(program_segment_) << 16 | program_offset_ : long_register(base);
    set_long_register(low_field(), (from & 0xFFFF'0000) | ((from + displacement) & 0xFFFF));
  } else {
    const std::uint16_t from = relative ? program_offset_ : word_register(base);
    set_word_register(low_field(), static_cast<std::uint16_t>(from + displacement));
  }
}

// 3A and 3B: a port whose number is in the program, and the block instructions.
template <class Link>
template <class Value>
void Z8001<Link>::port_operation() {
  if (!privileged()) {
    return;
  }
  const unsigned operation = low_field();
  const bool special = (operation & 1) != 0;
  const bool out = (operation & 2) != 0;
  const std::uint16_t extension = fetch_word();
  if ((operation & 0x0C) == 4) {
    cycles_ += 12;
    if (out) {
      output<Value>(extension, special, get<Value>(high_field()));
    } else {
      set<Value>(high_field(), input<Value>(extension, special));
    }
    return;
  }
  if ((operation & 4) != 0) {
    cycles_ += kReservedCycles;
    return;
  }
  add_block_cycles(10);
  const unsigned source = high_field();
  const unsigned destination = (extension >> 4) & 15;
  constexpr int kSize = sizeof(Value);
  const int step = (operation & 8) != 0 ? -kSize : kSize;
  if (out) {
    const Value value = read<Value>(register_operand(source));
    output<Value>(word_register(destination), special, value);
    step_register(source, step);
  } else {
    write<Value>(register_operand(destination), input<Value>(word_register(source), special));
    step_register(destination, step);
  }
  const bool finished = count_down(extension >> 8);
  set_flag(kZero, finished); // measured
  if (!finished && (extension & 8) == 0) {
    repeat();
  }
}

template <class Link>
template <class Value>
void Z8001<Link>::shift_operation() {
  const unsigned operation = low_field();
  const unsigned index = high_field();
  if ((operation & 1) == 0) {
    static constexpr Rotation kRotations[] = {Rotation::Left, Rotation::Right, Rotation::LeftThroughCarry,
                                              Rotation::RightThroughCarry};
    const bool twice = (operation & 2) != 0;
    cycles_ += twice ? 7 : 6;
    set<Value>(index, rotate<Value>(get<Value>(index), kRotations[operation >> 2], twice));
    return;
  }
  const bool dynamic = (operation & 2) != 0;
  const bool arithmetic_shift = (operation & 8) != 0;
  const std::uint16_t extension = fetch_word();
  const std::uint16_t amount = dynamic ? word_register(extension >> 8) : extension;
  const int count = static_cast<std::int8_t>(amount & 0xFF);
  cycles_ += (dynamic ? 15 : 13) + 3 * (count < 0 ? -count : count);
  if ((operation & 4) == 0) {
    set<Value>(index, shift<Value>(get<Value>(index), count, arithmetic_shift));
    return;
  }
  if constexpr (sizeof(Value) == 2) {
    set_long_register(index, shift<std::uint32_t>(long_register(index), count, arithmetic_shift));
  }
}

// BA and BB: the block moves and comparisons.
template <class Link>
template <class Value>
void Z8001<Link>::block_operation() {
  const unsigned operation = low_field();
  const std::uint16_t extension = fetch_word();
  const unsigned source = high_field();
  const unsigned destination = (extension >> 4) & 15;
  const unsigned counter = extension >> 8;
  constexpr int kSize = sizeof(Value);
  const int step = (operation & 8) != 0 ? -kSize : kSize;
  if ((operation & 7) == 1) {
    add_block_cycles(9);
    write<Value>(register_operand(destination), read<Value>(register_operand(source)));
    step_register(source, step);
    step_register(destination, step);
    const bool finished = count_down(counter);
    set_flag(kZero, finished); // measured
    if (!finished && (extension & 8) == 0) {
      repeat();
    }
    return;
  }
  if ((operation & 1) != 0) {
    cycles_ += kReservedCycles;
    return;
  }
  const bool strings = (operation & 2) != 0;
  add_block_cycles(strings ? 14 : 9);
  const Value left = strings ? read<Value>(register_operand(destination)) : get<Value>(destination);
  const Value right = read<Value>(register_operand(source));
  compare<Value>(left, right);
  const bool met = condition(extension & 15);
  set_flag(kZero, met);
  step_register(source, step);
  if (strings) {
    step_register(destination, step);
  }
  const bool finished = count_down(counter);
  if ((operation & 4) != 0 && !finished && !met) {
    repeat();
  }
}

// B8: each byte is looked up in a table of 256; the TRT forms only look.
template <class Link>
void Z8001<Link>::translate_operation() {
  const unsigned operation = low_field();
  const std::uint16_t extension = fetch_word();
  if ((operation & 1) != 0) {
    cycles_ += kReservedCycles;
    return;
  }
  add_block_cycles(14);
  const unsigned text = high_field();
  const unsigned table = (extension >> 4) & 15;
  const bool test = (operation & 2) != 0;
  const std::uint8_t character = read<std::uint8_t>(register_operand(text));
  const std::uint8_t found = read<std::uint8_t>(based_operand(table, character));
  if (test) {
    set_flag(kZero, found == 0);
  } else {
    write<std::uint8_t>(register_operand(text), found);
  }
  set_byte_register(1, found); // RH1; the translating forms leave it there too
  step_register(text, (operation & 8) != 0 ? -1 : 1);
  const bool finished = count_down(extension >> 8);
  if ((operation & 4) != 0 && !finished && (!test || found == 0)) {
    repeat();
  }
}

// LDCTL: the control registers.
template <class Link>
void Z8001<Link>::control_operation() {
  cycles_ += 7;
  const unsigned index = high_field();
  const std::uint16_t value = word_register(index);
  switch (low_field()) {
  case 0x2: set_word_register(index, fcw_); break;
  case 0x3: set_word_register(index, refresh_); break;
  case 0x4: set_word_register(index, program_status_segment_); break;
  case 0x5: set_word_register(index, program_status_offset_); break;
  case 0x6: set_word_register(index, other_stack_segment_); break;
  case 0x7: set_word_register(index, other_stack_offset_); break;
  case 0xA: set_fcw(value); break;
  case 0xB: refresh_ = value; break;
  case 0xC: program_status_segment_ = value; break;
  case 0xD: program_status_offset_ = value & 0xFF00; break;
  case 0xE: other_stack_segment_ = value; break;
  case 0xF: other_stack_offset_ = value; break;
  default: break;
  }
}

// MSET, MRES, MBIT and MREQ: the lines that processors share a resource with.
template <class Link>
void Z8001<Link>::multi_micro_operation() {
  const unsigned operation = low_field();
  if (operation == 8 || operation == 9) {
    cycles_ += 5;
    multi_micro_out_ = operation == 8;
  } else if (operation == 10) {
    cycles_ += 7;
    set_flag(kSign, multi_micro_in_);
  } else if (operation == 13) {
    cycles_ += 12;
    set_flag(kZero, false);
    set_flag(kSign, false);
    if (multi_micro_in_) { // somebody else has it
      multi_micro_out_ = false;
      return;
    }
    multi_micro_out_ = true;
    cycles_ += 7 * word_register(high_field());
    set_word_register(high_field(), 0);
    set_flag(kZero, true);
  } else {
    cycles_ += kReservedCycles;
  }
}

// LDPS. The segmented form has a reserved word first and a long program counter.
template <class Link>
void Z8001<Link>::load_program_status(const Operand& operand) {
  const auto word_at = [&operand](unsigned distance) {
    return Operand{operand.space, offset_by(operand.address, distance)};
  };
  std::uint16_t new_fcw = 0;
  if (segmented()) {
    new_fcw = read<std::uint16_t>(word_at(2));
    set_long_program_counter(read<std::uint32_t>(word_at(4)));
  } else {
    new_fcw = read<std::uint16_t>(operand);
    program_offset_ = read<std::uint16_t>(word_at(2));
  }
  set_fcw(new_fcw);
}

template <class Link>
void Z8001<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("z8001", 1, [&] {
    sync_registers(archive);
    archive.sync("cycles", cycles_);
    archive.sync("program_segment", program_segment_);
    archive.sync("program_offset", program_offset_);
    archive.sync("program_status_segment", program_status_segment_);
    archive.sync("program_status_offset", program_status_offset_);
    archive.sync("refresh", refresh_);
    archive.sync("halted", halted_);
    archive.sync("repeating", repeating_);
    archive.sync("nmi_line", nmi_line_);
    archive.sync("nmi_pending", nmi_pending_);
    archive.sync("segment_trap_line", segment_trap_line_);
    archive.sync("vectored_line", vectored_line_);
    archive.sync("non_vectored_line", non_vectored_line_);
    archive.sync("multi_micro_in", multi_micro_in_);
    archive.sync("multi_micro_out", multi_micro_out_);
  });
}

} // namespace vitrine::devices
