// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2026 Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_VX0/GeneratedCpu.h @ 8b6cb28 (see v30.h)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The V30's execution unit: decoding, the ALU and the instructions it shares with the 80186. Included by v30.h.
//
// Each word() is one step of the microcode, a clock when nothing is in its way. end() goes at the end of the step that
// asks for the next instruction; one more step follows it, and then finish().

#pragma once

namespace vitrine::devices {

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::step() {
  if (halted_) {
    next_clock();
    if (halted_) {
      return;
    }
    if (!started_) {
      (void)load_opcode();
    }
    load_next();
    return;
  }
  load_next();
  if (halted_) {
    return;
  }
  if (!resume_) {
    if constexpr (requires { link_.instruction_start(pc_, pc_, true); }) {
      if (entry_ == Entry::kNone) {
        link_.instruction_start(segments[kCs], instruction_ip_, interrupt_taken_);
      }
    }
  }
  if (entry_ != Entry::kNone) {
    interrupt_taken_ = entry_ != Entry::kReset;
    run_entry();
  } else {
    interrupt_taken_ = false;
    run_instruction();
  }
  if (!resume_) {
    load_next();
  }
}

// ---- the sequencer ----

// A clock of the execution unit. It stands still while a second transfer waits behind one that isn't in its last cycle.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execution_clock() {
  do {
    next_clock();
  } while (request_queued_ && (bus_fetch_ || t_state_ < TState::kT3 || bytes_done_ + bus_bytes_ < active_.bytes));
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::word() {
  write_lookahead_ = write_waited_ && sequential_;
  sequential_ = true;
  if (word_ready_) {
    word_ready_ = false;
  } else {
    execution_clock();
    if (repeat_delay_) {
      repeat_delay_ = false;
      execution_clock();
    }
    if (branch_delay_) {
      branch_delay_ = false;
      execution_clock();
    }
  }
  write_waited_ = false;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::end() {
  end_requested_ = true;
  // On the V20 a write that finishes here still keeps the next instruction from overlapping.
  busy_at_end_ = request_pending_ || (!kWordBus && write_accepted_);
  if (!busy_at_end_ && flush_wait_ == FlushWait::kNone) {
    sample_boundary(queue_bytes_ > 0);
  }
}

// Waits until the bus unit has the data of a read, or has taken that of a write.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::sync_operand() {
  const auto ready = [this] {
    return read_count_ > 0 || (!request_queued_ && (!request_pending_ || write_accepted_)) || supplying_data_;
  };
  while (!ready()) {
    do {
      execution_clock();
    } while (request_pending_ && read_count_ == 0 && !write_accepted_ && !supplying_data_);
    write_waited_ = write_accepted_;
  }
  latch_operand();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::set_operand(std::uint16_t value) {
  operand_ = value;
  operand_valid_ = true;
  operand_clock_ = cycles_;
  if (request_pending_ && active_.write && !write_data_ready_) {
    supply_write_data();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::write(Space space) {
  const bool forwarding = read_count_ > 0;
  latch_operand();
  operand_valid_ = operand_valid_ || forwarding;
  request(space, true, 2);
}

// The write of a result to a memory operand.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::commit_operand() {
  using Kind = typename Operand::Kind;
  if (!native_) {
    if (second_.kind == Kind::kMemory) {
      write(Space::kData);
    }
    return;
  }
  const bool to_memory = first_.kind == Kind::kMemory || (!to_register_ && second_.kind == Kind::kMemory);
  if (to_memory && decoded_alu_ != Alu::kCmp) {
    if (operand_write_prepared_) {
      operand_write_prepared_ = false;
      return;
    }
    set_index(address_);
    write(Space::kData);
  }
}

// ---- the ALU ----

template <class Link, bool kWordBus>
std::uint16_t NecV30<Link, kWordBus>::result() {
  const bool wide = word_ || alu_ == Alu::kIncTwo || alu_ == Alu::kDecTwo;
  const std::uint32_t mask = wide ? 0xFFFF : 0xFF;
  const std::uint32_t sign = wide ? 0x8000 : 0x80;
  const std::uint32_t a = tmpb_;
  const std::uint32_t b = temp(alu_source_);
  const std::uint32_t carry_in = flags_ & x86::kCarry;
  constexpr std::uint16_t kRotateFlags = x86::kCarry | x86::kOverflow;
  bool carry = false;
  bool overflow = false;
  bool auxiliary = false;
  std::uint32_t value = b;
  previous_b_ = tmpb_;
  alu_flag_mask_ = kAluFlags;

  switch (alu_) {
  case Alu::kAdd:
  case Alu::kAdc:
  case Alu::kMultiply: {
    const std::uint32_t extra = alu_ == Alu::kAdc ? carry_in : 0;
    value = a + b + extra;
    carry = (a & mask) + (b & mask) + extra > mask;
    overflow = (~(a ^ b) & (a ^ value) & sign) != 0;
    auxiliary = ((a ^ b ^ value) & 0x10) != 0;
    break;
  }
  case Alu::kSub:
  case Alu::kSbb:
  case Alu::kCmp: {
    const std::uint32_t extra = alu_ == Alu::kSbb ? carry_in : 0;
    value = a - b - extra;
    carry = (a & mask) < (b & mask) + extra;
    overflow = ((a ^ b) & (a ^ value) & sign) != 0;
    auxiliary = ((a ^ b ^ value) & 0x10) != 0;
    break;
  }
  case Alu::kOr: value = a | b; break;
  case Alu::kAnd: value = a & b; break;
  case Alu::kXor: value = a ^ b; break;
  case Alu::kInc:
  case Alu::kIncTwo: {
    const std::uint32_t amount = alu_ == Alu::kInc ? 1 : 2;
    value = b + amount;
    carry = (b & mask) + amount > mask;
    overflow = (b & mask) == sign - 1;
    auxiliary = ((b ^ value ^ amount) & 0x10) != 0;
    alu_flag_mask_ = kAluFlags & ~x86::kCarry;
    break;
  }
  case Alu::kDec:
  case Alu::kDecTwo: {
    const std::uint32_t amount = alu_ == Alu::kDec ? 1 : 2;
    value = b - amount;
    carry = (b & mask) < amount;
    overflow = (b & mask) == sign;
    auxiliary = ((b ^ value ^ amount) & 0x10) != 0;
    alu_flag_mask_ = kAluFlags & ~x86::kCarry;
    break;
  }
  case Alu::kNot:
    value = ~b;
    alu_flag_mask_ = 0;
    break;
  case Alu::kNeg:
    value = 0 - b;
    carry = (b & mask) != 0;
    overflow = (b & mask) == sign;
    auxiliary = ((b ^ value) & 0x10) != 0;
    break;
  case Alu::kRol:
    carry = (b & sign) != 0;
    value = (b << 1) | (carry ? 1U : 0U);
    overflow = ((value & sign) != 0) != carry;
    alu_flag_mask_ = kRotateFlags;
    break;
  case Alu::kRor:
    carry = (b & 1) != 0;
    value = ((b & mask) >> 1) | (carry ? sign : 0);
    overflow = ((value ^ (value << 1)) & sign) != 0;
    alu_flag_mask_ = kRotateFlags;
    break;
  case Alu::kRcl:
    carry = (b & sign) != 0;
    value = (b << 1) | carry_in;
    overflow = ((value & sign) != 0) != carry;
    alu_flag_mask_ = kRotateFlags;
    break;
  case Alu::kRcr:
    carry = (b & 1) != 0;
    value = ((b & mask) >> 1) | (carry_in != 0 ? sign : 0);
    overflow = ((value ^ (value << 1)) & sign) != 0;
    alu_flag_mask_ = kRotateFlags;
    break;
  case Alu::kShl:
    carry = (b & sign) != 0;
    value = b << 1;
    overflow = ((value & sign) != 0) != carry;
    break;
  case Alu::kShr:
    carry = (b & 1) != 0;
    value = (b & mask) >> 1;
    overflow = (b & sign) != 0;
    break;
  case Alu::kSar:
    carry = (b & 1) != 0;
    value = ((b & mask) >> 1) | (b & sign);
    break;
  case Alu::kRol12:
    value = (b << 1) | ((b >> 11) & 1);
    alu_flag_mask_ = 0;
    break;
  case Alu::kAbsolute:
    absolute_negative_ = (b & sign) != 0;
    value = (absolute_negative_ ? 0 - b : b) & mask;
    break;
  case Alu::kAdjustAscii:
    temp(alu_source_) &= 15;
    value = temp(alu_source_);
    break;
  case Alu::kAdjustDecimal:
  case Alu::kPass: break;
  case Alu::kDivide: {
    const std::int32_t partial = static_cast<std::int32_t>(a & mask) + divide_high_;
    const auto divisor = static_cast<std::int32_t>(b & mask);
    const std::int32_t candidate = partial + (divide_negative_ ? divisor : -divisor);
    value = static_cast<std::uint32_t>(candidate);
    carry = candidate < 0;
    break;
  }
  case Alu::kBitMask: value = 1U << (b & (wide ? 15 : 7)); break;
  }

  const bool ascii = adjust_ == Alu::kAdjustAscii;
  if (adjust_ != Alu::kPass) {
    carry = adjust_carry_;
    auxiliary = adjust_auxiliary_;
    adjust_ = Alu::kPass;
  }

  const std::uint32_t masked = value & mask;
  // A plain copy tests all 16 bits, CX for a byte string among them. ZF doesn't see that.
  alu_zero_ = (alu_ == Alu::kPass ? value & 0xFFFF : masked) == 0;
  alu_flags_ = static_cast<std::uint16_t>((carry ? x86::kCarry : 0) | (auxiliary ? x86::kAuxiliary : 0) |
                                          (overflow ? x86::kOverflow : 0) | (masked == 0 ? x86::kZero : 0) |
                                          ((masked & sign) != 0 ? x86::kSign : 0) | x86::kParityFlag[masked & 0xFF]);
  if (!native_) {
    alu_flag_mask_ &= static_cast<std::uint16_t>(~x86::kOverflow);
    if (!extended_ && (opcode_ & 0xCF) == 0x09) { // DAD changes the carry alone
      flags_ = static_cast<std::uint16_t>((flags_ & ~x86::kCarry) | (alu_flags_ & x86::kCarry));
    }
  }
  if (alu_writes_flags_) {
    commit_flags();
  }
  return static_cast<std::uint16_t>(ascii ? value & 15 : value);
}

// The constant that a decimal adjustment adds or takes, from AL and the flags.
template <class Link, bool kWordBus>
std::uint16_t NecV30<Link, kWordBus>::adjustment() {
  const bool decimal = alu_ == Alu::kAdjustDecimal;
  const auto value = static_cast<std::uint8_t>(native_ ? tmpb_ : tmpa_);
  const bool auxiliary = (flags_ & x86::kAuxiliary) != 0;
  adjust_ = alu_;
  adjust_auxiliary_ = auxiliary || (value & 0x0F) > 9;
  adjust_carry_ =
      decimal ? (flags_ & x86::kCarry) != 0 || value > (auxiliary ? 0x9F : 0x99) : adjust_auxiliary_;
  return static_cast<std::uint16_t>((adjust_auxiliary_ ? 0x06 : 0) | (decimal && adjust_carry_ ? 0x60 : 0));
}

// A step that repeats itself, a clock a turn, until the loop counter runs out. True while there is another turn.
template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::repeat_alu(Alu operation, Temp source, bool writes_flags) {
  set_alu(operation, source);
  alu_writes_flags_ = writes_flags;
  --count_;
  if (count_ != 0) {
    return true;
  }
  if (operation == Alu::kRol12 || (!writes_flags && operation >= Alu::kRol && operation <= Alu::kSar)) {
    temp(source) = result();
  }
  repeat_delay_ = true;
  return false;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::set_decoded_alu(Temp source) {
  set_alu(decoded_alu_, source);
}

// A multiplication's turn: B:A shifts right, with the sum in B if A's low bit was set. Bytes shift both halves of A.
template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::repeat_multiply() {
  const std::uint32_t mask = word_ ? 0xFFFF : 0xFF;
  const std::uint32_t high = (tmpa_ & 1) != 0 ? (tmpb_ & mask) | (alu_carry() ? mask + 1 : 0) : previous_b_ & mask;
  const std::uint32_t shifted = (tmpa_ >> 1) & (word_ ? 0x7FFFU : 0x7F7FU);
  tmpa_ = static_cast<std::uint16_t>(shifted | ((high & 1) != 0 ? (word_ ? 0x8000U : 0x8080U) : 0U));
  tmpb_ = static_cast<std::uint16_t>(high >> 1);
  return repeat_alu(Alu::kMultiply, Temp::kC);
}

// A division's turn, non-restoring: the remainder shifts left, and C is taken from it or added to it by its sign.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::prepare_divide(bool repeated) {
  const std::uint32_t mask = word_ ? 0xFFFF : 0xFF;
  const std::uint32_t sign = word_ ? 0x8000 : 0x80;
  divide_negative_ = alu_carry();
  if (repeated) {
    if (alu_ == Alu::kPass) {
      tmpb_ = previous_b_;
    }
    const std::int32_t partial =
        static_cast<std::int32_t>(tmpb_ & mask) - (divide_negative_ ? static_cast<std::int32_t>(mask + 1) : 0);
    const std::int32_t shifted = partial * 2 + ((tmpa_ & sign) != 0 ? 1 : 0);
    const std::uint32_t low = static_cast<std::uint32_t>(shifted) & mask;
    divide_high_ = shifted - static_cast<std::int32_t>(low);
    tmpb_ = static_cast<std::uint16_t>(low);
  } else if (divide_negative_) {
    tmpb_ = static_cast<std::uint16_t>((tmpb_ + tmpc_) & mask);
  }
  tmpa_ = static_cast<std::uint16_t>(((tmpa_ << 1) | (divide_negative_ ? 0 : 1)) & mask);
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::repeat_divide() {
  prepare_divide(true);
  return repeat_alu(Alu::kDivide, Temp::kC);
}

// The last quotient bit, and the remainder put right.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::finish_divide() {
  prepare_divide(false);
  set_alu(Alu::kDivide, Temp::kC);
}

// ---- operands ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::set_reg8(int index, std::uint16_t value) {
  if (!native_ && decoded_alu_ == Alu::kCmp && index == 0) {
    return; // 8080 CMP
  }
  std::uint16_t& target = regs[static_cast<std::size_t>(index & 3)];
  target = (index & 4) != 0 ? static_cast<std::uint16_t>((target & 0x00FF) | (value << 8))
                            : static_cast<std::uint16_t>((target & 0xFF00) | (value & 0xFF));
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::set_segment(int index, std::uint16_t value, bool from_operand) {
  segments[static_cast<std::size_t>(index & 3)] = value;
  if (index == kCs) {
    cs_clock_ = cycles_;
    cs_from_operand_ = from_operand;
  }
}

template <class Link, bool kWordBus>
std::uint16_t NecV30<Link, kWordBus>::read_operand(Operand operand) {
  using Kind = typename Operand::Kind;
  switch (operand.kind) {
  case Kind::kWord: return regs[operand.index];
  case Kind::kByte: return reg8(operand.index);
  case Kind::kSegment: return segments[operand.index & 3];
  case Kind::kMemory: break;
  }
  operand_valid_ = false;
  return read_count_ > 0 ? reads_[static_cast<std::size_t>(read_head_)] : operand_;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::write_operand(Operand operand, std::uint16_t value) {
  using Kind = typename Operand::Kind;
  if (decoded_alu_ == Alu::kCmp) {
    return;
  }
  switch (operand.kind) {
  case Kind::kWord: regs[operand.index] = value; break;
  case Kind::kByte: set_reg8(operand.index, value); break;
  case Kind::kSegment: set_segment(operand.index, value); break;
  case Kind::kMemory: set_operand(value); break;
  }
}

template <class Link, bool kWordBus>
typename NecV30<Link, kWordBus>::Operand NecV30<Link, kWordBus>::register_operand(int index) const {
  // INS and EXT name byte registers, whatever they work on.
  const bool byte = !word_ || (extended_ && (opcode_ & 0xF0) == 0x30);
  return {byte ? Operand::Kind::kByte : Operand::Kind::kWord, static_cast<std::uint8_t>(index)};
}

// ---- decoding ----

namespace v30_detail {

constexpr bool in(std::uint8_t opcode, int first, int last) { return opcode >= first && opcode <= last; }

constexpr bool has_modrm(std::uint8_t opcode, bool extended) {
  if (extended) {
    return in(opcode, 0x10, 0x1F) || in(opcode, 0x28, 0x3F);
  }
  return (opcode < 0x40 && (opcode & 7) < 4) || in(opcode, 0x62, 0x63) || in(opcode, 0x66, 0x67) || opcode == 0x69 ||
         opcode == 0x6B || in(opcode, 0x80, 0x8F) || in(opcode, 0xC0, 0xC1) || in(opcode, 0xC4, 0xC7) ||
         in(opcode, 0xD0, 0xD3) || in(opcode, 0xD8, 0xDF) || in(opcode, 0xF6, 0xF7) || opcode >= 0xFE;
}

// The memory operand is read before the first step.
constexpr bool reads_operand(std::uint8_t opcode, bool extended) {
  if (extended) {
    return in(opcode, 0x10, 0x1F) || opcode == 0x28 || opcode == 0x2A;
  }
  return !(in(opcode, 0x88, 0x89) || opcode == 0x8C || opcode == 0x8D || opcode == 0x8F || in(opcode, 0xC6, 0xC7));
}

constexpr bool is_word(std::uint8_t opcode, bool extended, bool native) {
  if (!native) {
    if (extended) {
      return true;
    }
    return !(in(opcode, 0x40, 0xBF) || (opcode < 0x40 && ((opcode & 7) >= 4 || (opcode & 0x0F) == 0x02 ||
                                                         (opcode & 0x0F) == 0x0A) &&
                                        opcode != 0x22 && opcode != 0x2A && opcode != 0x2F && opcode != 0x37 &&
                                        opcode != 0x3F) ||
             (opcode >= 0xC0 && (opcode & 7) == 6) || opcode == 0xD3 || opcode == 0xDB);
  }
  if (extended) {
    return !((in(opcode, 0x10, 0x3F) && (opcode & 1) == 0) || in(opcode, 0x20, 0x27));
  }
  if (opcode < 0x40) {
    return (opcode & 7) == 6 || (opcode & 0x27) == 0x07 || ((opcode & 7) < 6 && (opcode & 1) != 0);
  }
  if (in(opcode, 0x6C, 0x6F) || in(opcode, 0x80, 0x8B) || in(opcode, 0xA0, 0xAF) || in(opcode, 0xE4, 0xE7) ||
      in(opcode, 0xEC, 0xEF)) {
    return (opcode & 1) != 0;
  }
  return !(in(opcode, 0xB0, 0xB7) || opcode == 0xC0 || opcode == 0xC6 || opcode == 0xD0 || opcode == 0xD2 ||
           in(opcode, 0xD4, 0xD7) || opcode == 0xE0 || opcode == 0xF6 || opcode == 0xFE);
}

} // namespace v30_detail

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::decode_operands() {
  using Kind = typename Operand::Kind;
  using v30_detail::in;
  word_ = v30_detail::is_word(opcode_, extended_, native_);
  to_register_ = false;
  if (!native_) {
    decode_8080_operands();
    return;
  }
  decoded_alu_ = Alu::kPass;
  const int reg = (modrm_ >> 3) & 7;
  const bool modrm = v30_detail::has_modrm(opcode_, extended_);
  bool segment = false;
  if (!extended_) {
    constexpr std::array<Alu, 8> kArithmetic = {Alu::kAdd, Alu::kOr,  Alu::kAdc, Alu::kSbb,
                                                Alu::kAnd, Alu::kSub, Alu::kXor, Alu::kCmp};
    constexpr std::array<Alu, 8> kShifts = {Alu::kRol, Alu::kRor, Alu::kRcl, Alu::kRcr,
                                            Alu::kShl, Alu::kShr, Alu::kShl, Alu::kSar};
    constexpr std::array<Alu, 8> kUnary = {Alu::kAnd,      Alu::kAnd,      Alu::kNot,    Alu::kNeg,
                                           Alu::kMultiply, Alu::kMultiply, Alu::kDivide, Alu::kDivide};
    if (opcode_ < 0x40) {
      decoded_alu_ = kArithmetic[opcode_ >> 3];
    } else if (opcode_ < 0x50) {
      decoded_alu_ = opcode_ < 0x48 ? Alu::kInc : Alu::kDec;
    } else if (in(opcode_, 0x80, 0x83)) {
      decoded_alu_ = kArithmetic[static_cast<std::size_t>(reg)];
    } else if (in(opcode_, 0xC0, 0xC1) || in(opcode_, 0xD0, 0xD3)) {
      decoded_alu_ = kShifts[static_cast<std::size_t>(reg)];
    } else if (in(opcode_, 0xF6, 0xF7)) {
      decoded_alu_ = kUnary[static_cast<std::size_t>(reg)];
    } else if (opcode_ >= 0xFE) {
      decoded_alu_ = (reg & 1) == 0 ? Alu::kInc : Alu::kDec;
    }
    segment = opcode_ == 0x8C || opcode_ == 0x8E;
    to_register_ = modrm && ((opcode_ < 0x40 && (opcode_ & 2) != 0) || in(opcode_, 0x8A, 0x8B) || opcode_ == 0x8E);
    // A load or store of a segment register, whichever it is, holds interrupts off for one instruction.
    if (segment || (opcode_ < 0x20 && (opcode_ & 7) == 7)) {
      segment_shadow_ = true;
    }
  }
  const bool accumulator = !extended_ && !modrm && !in(opcode_, 0x40, 0x5F) && !in(opcode_, 0x90, 0x97) &&
                           !in(opcode_, 0xB0, 0xBF);
  first_ = register_operand(accumulator ? 0 : opcode_ & 7);
  second_ = {Kind::kSegment, static_cast<std::uint8_t>((opcode_ >> 3) & 3)};
  if (modrm) {
    first_ = (modrm_ & 0xC0) == 0xC0 ? register_operand(modrm_ & 7) : Operand{Kind::kMemory, 0};
    second_ = segment ? Operand{Kind::kSegment, static_cast<std::uint8_t>(reg & 3)} : register_operand(reg);
    if (to_register_) {
      const Operand other = first_;
      first_ = second_;
      second_ = other;
    }
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::address_clocks() {
  do {
    execution_clock();
    --address_delay_;
  } while (address_delay_ > 0);
}

// The effective address, by its own adder. The ALU is left holding it for LEA and the far pointers.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::prepare_address() {
  const int rm = modrm_ & 7;
  const int mode = modrm_ >> 6;
  const bool direct = mode == 0 && rm == 6;
  default_segment_ = (rm == 2 || rm == 3 || rm == 6) && !direct ? kSs : kDs;
  std::uint32_t base = 0;
  switch (rm) {
  case 0: base = regs[kBx] + regs[kSi]; break;
  case 1: base = regs[kBx] + regs[kDi]; break;
  case 2: base = regs[kBp] + regs[kSi]; break;
  case 3: base = regs[kBp] + regs[kDi]; break;
  case 4: base = regs[kSi]; break;
  case 5: base = regs[kDi]; break;
  case 6: base = direct ? 0U : regs[kBp]; break;
  default: base = regs[kBx]; break;
  }
  address_ = static_cast<std::uint16_t>(base + displacement_);
  set_index(address_);
  tmpa_ = address_;
  set_alu(Alu::kPass, Temp::kA);
  decode_operands();
}

// The ModR/M byte, the address and the first read.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::load_modrm() {
  const auto take = [this](bool& stalled) {
    execution_clock();
    while (queue_bytes_ == 0) {
      stalled = true;
      execution_clock();
    }
  };
  bool ignored = false;
  take(ignored);
  modrm_ = take_queue_byte(false, false);
  const bool reads = v30_detail::reads_operand(opcode_, extended_);
  // The two unary groups choose their routine by the ModR/M byte, which takes a clock.
  const bool group = !extended_ && (opcode_ == 0xF6 || opcode_ == 0xF7 || opcode_ >= 0xFE);

  if ((modrm_ & 0xC0) == 0xC0) {
    decode_operands();
    word_ready_ = !group;
    return;
  }
  const int mode = modrm_ >> 6;
  displacement_bytes_ = mode == 1 ? 1 : mode == 2 || (modrm_ & 7) == 6 ? 2 : 0;
  displacement_ = 0;
  displacement_stalled_ = false;
  const bool writes = !extended_ && opcode_ == 0x8C;
  const bool transfers = reads || writes;
  for (int i = 0; i < displacement_bytes_; ++i) {
    if (displacement_bytes_ == 1 || i == 1) {
      take(displacement_stalled_); // the adder's clock before the last byte
    }
    take(displacement_stalled_);
    displacement_ = static_cast<std::uint16_t>(displacement_ | (take_queue_byte(false, false) << (i * 8)));
  }
  if (displacement_bytes_ == 1) {
    displacement_ = extended(displacement_);
  }
  if (!transfers) {
    prepare_address();
    word_ready_ = displacement_bytes_ != 0;
    return;
  }
  address_delay_ = displacement_bytes_ == 0 ? 4 : displacement_stalled_ ? 3 : 2;
  address_clocks();
  prepare_address();
  if (reads) {
    request(Space::kData, false, 0);
    do {
      execution_clock();
    } while (request_pending_);
    latch_operand();
  } else {
    request(Space::kData, true, 0);
    operand_write_prepared_ = true;
  }
  if (group) {
    execution_clock();
  }
}

// The instructions the decoder does without the microcode. True for a prefix.
template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::run_prefix() {
  switch (opcode_) {
  case 0x26:
  case 0x2E:
  case 0x36:
  case 0x3E: segment_override_ = static_cast<std::uint8_t>((opcode_ >> 3) & 3); break;
  case 0x0F: extended_ = true; break;
  case 0x64: // REPNC
  case 0x65: // REPC
  case 0xF2:
  case 0xF3: repeat_prefix_ = opcode_; break;
  case 0xF0:
  case 0xF1: locked_ = true; break;
  default: return false;
  }
  // An interrupted string instruction goes back by the number of different prefixes, not by their bytes.
  prefix_count_ = static_cast<std::uint8_t>((locked_ ? 1 : 0) + (repeat_prefix_ != 0 ? 1 : 0) +
                                            (segment_override_ != 0xFF ? 1 : 0));
  return true;
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::run_instruction() {
  if (resume_) {
    resume_ = false;
    execute(true);
    return;
  }
  while (native_ ? run_prefix() : !extended_ && opcode_ == 0xED) {
    extended_ = extended_ || !native_;
    prefix_clock_ = true;
    execution_clock();
    prefix_clock_ = false;
    do {
      execution_clock();
    } while (queue_bytes_ == 0 || queue_status_ != 0);
    opcode_ = take_queue_byte(!extended_, false);
    if (extended_) {
      break;
    }
  }

  // The flag instructions and HALT, done by the decoder.
  bool decoder_only = true;
  if (extended_) {
    decoder_only = false;
  } else if (opcode_ == (native_ ? 0xF4 : 0x76)) {
    enter_halt();
    return;
  } else if (opcode_ == (native_ ? 0xF5 : 0x3F)) {
    forwarded_flags() ^= x86::kCarry;
  } else if (native_ && opcode_ == 0xF8) {
    forwarded_flags() &= static_cast<std::uint16_t>(~x86::kCarry);
  } else if (opcode_ == (native_ ? 0xF9 : 0x37)) {
    forwarded_flags() |= x86::kCarry;
  } else if (opcode_ == (native_ ? 0xFA : 0xF3)) {
    forwarded_flags() &= static_cast<std::uint16_t>(~x86::kInterrupt);
  } else if (opcode_ == 0xFB) {
    next_flags_ = static_cast<std::uint16_t>(forwarded_flags() | x86::kInterrupt);
    flags_pending_ = true;
  } else if (native_ && opcode_ == 0xFC) {
    forwarded_flags() &= static_cast<std::uint16_t>(~x86::kDirection);
  } else if (native_ && opcode_ == 0xFD) {
    forwarded_flags() |= x86::kDirection;
  } else {
    decoder_only = false;
  }
  if (decoder_only) {
    execution_clock();
    boundary_interrupts_ = (decode_flags_ & x86::kInterrupt) != 0;
    sample_boundary(queue_bytes_ > 0);
    while (request_pending_ || (flush_wait_ != FlushWait::kNone && !flush_overlaps_interrupt_)) {
      execution_clock();
    }
    retire();
    return;
  }

  if (!native_) {
    decode_operands();
    if (extended_) {
      execute_8080_extended();
    } else {
      address_8080();
      execute_8080();
    }
    return;
  }
  if (v30_detail::has_modrm(opcode_, extended_)) {
    load_modrm();
  } else {
    decode_operands();
  }
  execute(false);
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::condition(int code) const {
  const bool carry = (flags_ & x86::kCarry) != 0;
  const bool zero = (flags_ & x86::kZero) != 0;
  const bool sign = (flags_ & x86::kSign) != 0;
  const bool overflow = (flags_ & x86::kOverflow) != 0;
  bool met = false;
  switch (code >> 1) {
  case 0: met = overflow; break;
  case 1: met = carry; break;
  case 2: met = zero; break;
  case 3: met = carry || zero; break;
  case 4: met = sign; break;
  case 5: met = (flags_ & x86::kParity) != 0; break;
  case 6: met = sign != overflow; break;
  default: met = zero || sign != overflow; break;
  }
  return met != ((code & 1) != 0);
}

// ---- pieces that several instructions share ----

// Two steps that take an immediate operand; one if it is a byte, which is sign-extended.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::immediate_to(Temp target, bool short_form) {
  word();
  temp(target) = extended(immediate_byte());
  if (short_form) {
    jump();
    return;
  }
  word();
  const std::uint8_t high = immediate_byte();
  temp(target) = static_cast<std::uint16_t>((temp(target) & 0xFF) | (high << 8));
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::immediate_word(Temp target) {
  immediate_to(target, false);
}

// The end of a jump: B is the displacement, and A the PC.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::branch_relative() {
  word();
  wait_flush(true, false);
  flush(result(), false, true, true);
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::repeat_end() {
  word();
  regs[kCx] = count_;
  far_jump();
  word();
  tmpb_ = regs[kCx];
  set_alu(Alu::kPass, Temp::kB);
  word();
  (void)result();
  tmpb_ = program_counter();
  set_alu(Alu::kSub, Temp::kA);
  word();
  if (alu_zero_) {
    jump();
    word();
    end_idle();
    return;
  }
  word();
  if (!(repeat_flags_match() && interrupt_waiting(instruction_trap_))) {
    word();
    end_idle();
    return;
  }
  // Interrupted: PC goes back to the prefixes.
  jump();
  word();
  tmpa_ = prefix_count_;
  word();
  tmpb_ = result();
  set_alu(Alu::kDec, Temp::kB);
  branch_relative();
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::repeat_flags_match() const {
  if ((opcode_ & 0xFE) == 0xA6 || (opcode_ & 0xFE) == 0xAE) {
    if (repeat_prefix_ == 0x64 || repeat_prefix_ == 0x65) {
      return ((flags_ & x86::kCarry) != 0) == (repeat_prefix_ == 0x65);
    }
    return ((flags_ & x86::kZero) != 0) == (repeat_prefix_ == 0xF3);
  }
  return true;
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::repeat_again(bool waiting) {
  --count_;
  if (count_ == 0) {
    return false;
  }
  if (opcode_ == 0xE0 || opcode_ == 0xE1) {
    return ((flags_ & x86::kZero) != 0) == ((opcode_ & 1) != 0);
  }
  return !waiting && repeat_flags_match();
}

// The step that decides about another turn of a repeated string instruction. The turn runs in the next step().
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::repeat_or_end() {
  if (repeat_again(interrupt_waiting(instruction_trap_))) {
    jump();
    resume_ = true;
  }
}

// INT n's routine, B holding n. BRKEM and CALLN push PSW as it was and clear or set MD.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::interrupt_routine(bool enter_8080) {
  far_jump();
  word();
  tmpb_ &= 0xFF;
  set_alu(Alu::kAdd, Temp::kB);
  word();
  tmpb_ = result();
  suspend();
  vector_access_ = true;
  word_ = true;
  word();
  wait_slot();
  set_index(result());
  read(Space::kPort);
  word();
  tmpb_ = result();
  set_alu(Alu::kIncTwo, Temp::kB);
  word();
  wait_slot();
  set_index(result());
  read(Space::kPort);
  word();
  tmpc_ = take_operand();
  word();
  tmpb_ = regs[kSp];
  set_alu(Alu::kDecTwo, Temp::kB);
  word();
  tmpa_ = take_operand();
  word();
  sync_operand();
  set_operand(flags_);
  word();
  wait_slot();
  tmpb_ = result();
  set_index(tmpb_);
  if (enter_8080) {
    flags_ |= kModeFlag;
  } else {
    flags_ &= static_cast<std::uint16_t>(~(x86::kTrap | x86::kInterrupt));
  }
  write(Space::kStack);
  word();
  sync_operand();
  {
    const std::uint16_t address = result();
    set_operand(segments[kCs]);
    set_index(address);
  }
  if (!enter_8080) {
    flags_ |= kModeFlag;
    idle(2);
  } else {
    --count_;
    if (count_ != 0) {
      jump(); // CALLN
      word();
    } else {
      word();
      mode_writable_ = true;
      flags_ &= static_cast<std::uint16_t>(~kModeFlag);
      word();
    }
  }
  word();
  wait_slot();
  {
    const std::uint16_t address = result();
    set_segment(kCs, tmpa_);
    tmpb_ = address;
  }
  write(Space::kStack);
  word();
  sync_operand();
  {
    const std::uint16_t address = result();
    set_operand(program_counter());
    set_index(address);
  }
  word();
  wait_slot();
  pc_ = tmpc_;
  write(Space::kStack);
  word();
  wait_flush(true, false);
  regs[kSp] = result();
  flush(pc_, false, false, true);
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::return_from_interrupt() {
  far_jump();
  word();
  set_alu(Alu::kIncTwo, Temp::kA);
  word();
  wait_slot();
  tmpa_ = result();
  set_index(tmpa_);
  suspend();
  read(Space::kStack);
  word();
  pc_ = take_operand();
  word();
  wait_slot();
  tmpa_ = result();
  set_index(tmpa_);
  read(Space::kStack);
  word();
  wait_flush(false, true);
  set_segment(kCs, take_operand(), true);
  flush(pc_, true, false, false);
  word();
  regs[kSp] = result();
  word();
  write_flags(take_operand());
  end_idle();
}

// CALL to B:A.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::far_call() {
  far_jump();
  word();
  tmpc_ = tmpb_;
  tmpb_ = regs[kSp];
  suspend();
  word();
  sync_operand();
  set_operand(segments[kCs]);
  set_alu(Alu::kDecTwo, Temp::kB);
  word();
  wait_slot();
  set_index(result());
  write(Space::kStack);
  word();
  sync_operand();
  {
    const std::uint16_t address = result();
    set_operand(program_counter());
    tmpb_ = address;
  }
  word();
  wait_slot();
  {
    const std::uint16_t address = result();
    set_segment(kCs, tmpc_);
    set_index(address);
  }
  write(Space::kStack);
  word();
  wait_flush(true, false);
  flush(tmpa_, false, false, true);
  end();
  word();
  regs[kSp] = result();
  finish();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::far_return() {
  far_jump();
  word();
  tmpc_ = take_operand();
  set_alu(Alu::kAdd, Temp::kA);
  word();
  regs[kSp] = result();
  word();
  set_segment(kCs, take_operand(), true);
  word();
  wait_flush(true, false);
  flush(tmpc_, false, false, true);
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::shift_by_count() {
  far_jump();
  word();
  if (alu_zero_) {
    jump();
  } else {
    do {
      word();
      tmpb_ = result();
    } while (repeat_alu(decoded_alu_, Temp::kB, true));
    word();
    wait_slot();
    write_operand(first_, result());
    commit_operand();
  }
  word();
  end_idle();
}

// ---- multiplication and division ----

// CY and V say whether the product's upper half is needed.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::multiply_flags() {
  far_jump();
  word();
  flags_ &= static_cast<std::uint16_t>(~(x86::kCarry | x86::kOverflow));
  word();
  if (alu_zero_) {
    jump();
  } else {
    word();
    flags_ |= x86::kCarry | x86::kOverflow;
  }
  word();
  end_idle();
}

// A signed product's upper half is needed unless it is the lower half's sign.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::check_signed_product() {
  far_jump();
  word();
  tmpb_ = tmpa_;
  set_alu(Alu::kAdd, Temp::kB);
  word();
  (void)result();
  tmpb_ = 0;
  commit_flags();
  set_alu(Alu::kAdc, Temp::kC);
  word();
  (void)result();
  multiply_flags();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::multiply_unsigned() {
  word();
  tmpc_ = read_operand(first_);
  tmpb_ = 0;
  set_alu(Alu::kPass, Temp::kC);
  word();
  tmpa_ = regs[kAx];
  word();
  count_ = 8;
  if (word_) {
    word();
    count_ = 16;
  } else {
    jump();
  }
  do {
    word();
    tmpb_ = result();
  } while (repeat_multiply());
  word();
  set_alu(Alu::kPass, Temp::kB);
  word();
  regs[kAx] = tmpa_;
  if (word_) {
    word();
    (void)result();
    regs[kDx] = tmpb_;
  } else {
    jump();
    word();
    (void)result();
    set_reg8(4, tmpb_);
  }
  multiply_flags();
}

// A and B multiplied with their signs: F6 and F7 /5 (AX and an operand), 69 and 6B (an operand and an immediate).
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::multiply_signed() {
  far_jump();
  word();
  {
    const std::uint16_t absolute = result();
    tmpb_ = tmpa_;
    tmpa_ = absolute;
  }
  capture_sign();
  word();
  word();
  tmpc_ = result();
  tmpb_ = 0;
  set_alu(Alu::kPass, Temp::kC);
  word();
  count_ = 8;
  if (word_) {
    word();
    count_ = 16;
  } else {
    jump();
  }
  do {
    word();
    tmpb_ = result();
  } while (repeat_multiply());
  word();
  tmpc_ = tmpb_;
  if (!result_negative_) {
    jump();
  } else {
    word();
    set_alu(Alu::kNeg, Temp::kA);
    word();
    tmpa_ = result();
    commit_flags();
    set_alu(Alu::kNeg, Temp::kB);
    word();
    if (alu_carry()) {
      word();
      set_alu(Alu::kNot, Temp::kB);
    } else {
      jump();
    }
    word();
    tmpc_ = result();
    tmpb_ = tmpc_;
  }
  word();
  if (!extended_ && (opcode_ == 0x69 || opcode_ == 0x6B)) {
    write_operand(second_, tmpa_);
    check_signed_product();
    return;
  }
  tmpc_ = tmpb_;
  if (word_) {
    word();
    regs[kDx] = tmpb_;
    word();
    regs[kAx] = tmpa_;
  } else {
    jump();
    word();
    set_reg8(4, tmpb_);
    word();
    set_reg8(0, tmpa_);
  }
  check_signed_product();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::divide_unsigned() {
  word();
  tmpc_ = read_operand(first_);
  tmpa_ = regs[kAx];
  set_alu(Alu::kSub, Temp::kC);
  word();
  tmpb_ = regs[kDx];
  if (word_) {
    word();
    count_ = 16;
    word();
    (void)result();
    commit_flags();
    jump();
  } else {
    jump();
    word();
    tmpb_ = swapped_ax();
    word();
    count_ = 8;
    word();
    (void)result();
    commit_flags();
  }
  word();
  if (!alu_carry()) {
    // The quotient wouldn't fit: INT 0, with PC after the instruction.
    jump();
    word();
    tmpb_ = 0;
    interrupt_routine(false);
    return;
  }
  do {
    word();
    tmpb_ = result();
  } while (repeat_divide());
  word();
  tmpb_ = result();
  finish_divide();
  word();
  regs[kAx] = tmpa_;
  if (word_) {
    word();
    regs[kDx] = tmpb_;
  } else {
    jump();
    word();
    set_reg8(4, tmpb_);
  }
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::divide_signed() {
  word();
  tmpb_ = read_operand(first_);
  set_alu(Alu::kAbsolute, Temp::kB);
  word();
  count_ = 8;
  flags_ |= x86::kCarry | x86::kOverflow;
  word();
  tmpc_ = result();
  set_alu(Alu::kPass, Temp::kB);
  word();
  tmpa_ = result();
  tmpb_ = regs[kDx];
  if (word_) {
    word();
    count_ = 16;
    jump();
  } else {
    jump();
    word();
    tmpb_ = swapped_ax();
  }
  word();
  capture_sign();
  word();
  far_jump();

  word();
  tmpa_ = regs[kAx];
  set_alu(Alu::kNeg, Temp::kA);
  word();
  set_operand(tmpb_);
  if (negative(tmpb_)) {
    word();
    tmpa_ = result();
    commit_flags();
    set_alu(Alu::kNeg, Temp::kB);
    word();
    if (alu_carry()) {
      word();
      set_alu(Alu::kNot, Temp::kB);
    } else {
      jump();
    }
    word();
    tmpb_ = result();
  } else {
    jump();
  }
  word();
  set_alu(Alu::kSub, Temp::kC);
  word();
  (void)result();
  commit_flags();
  far_jump();

  word();
  if ((flags_ & x86::kCarry) == 0) {
    word();
    tmpb_ = 0;
    interrupt_routine(false);
    return;
  }
  jump();
  do {
    word();
    tmpb_ = result();
  } while (repeat_divide());
  word();
  tmpb_ = result();
  finish_divide();
  word();
  tmpc_ = tmpb_;
  set_alu(Alu::kPass, Temp::kA);
  word();
  (void)result();
  operand_valid_ = false;
  tmpb_ = operand_;
  commit_flags();
  set_alu(Alu::kNeg, Temp::kA);
  word();
  if (alu_less()) {
    jump();
    word();
    tmpb_ = 0;
    interrupt_routine(false);
    return;
  }
  word();
  if (!result_negative_) {
    jump();
  } else {
    word();
    tmpa_ = result();
  }
  word();
  set_alu(Alu::kNeg, Temp::kC);
  word();
  if (!negative(tmpb_)) {
    jump();
  } else {
    word();
    tmpc_ = result();
  }
  word();
  regs[kAx] = tmpa_;
  if (word_) {
    word();
    regs[kDx] = tmpc_;
  } else {
    jump();
    word();
    set_reg8(4, tmpc_);
  }
  end_idle();
}

// ---- the 80186's stack instructions ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::enter() {
  word();
  tmpa_ = immediate_byte();
  tmpb_ = regs[kSp];
  set_alu(Alu::kDecTwo, Temp::kB);
  word();
  {
    const std::uint8_t high = immediate_byte();
    set_index(result());
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (high << 8));
  }
  word();
  wait_slot();
  write(Space::kStack);
  word();
  sync_operand();
  set_operand(regs[kBp]);
  far_jump();

  word();
  {
    const std::uint8_t level = immediate_byte();
    regs[kSp] = result();
    tmpb_ = level;
  }
  word();
  tmpb_ &= 0xFF;
  set_alu(Alu::kPass, Temp::kB);
  word();
  (void)result();
  set_alu(Alu::kDec, Temp::kB);
  word();
  tmpc_ = regs[kSp];
  if (alu_zero_) {
    jump();
  } else {
    word();
    (void)result();
    set_alu(Alu::kDec, Temp::kB);
    word();
    const bool last = alu_zero_;
    count_ = result();
    if (last) {
      jump();
    } else {
      bool again = true;
      while (again) {
        word();
        tmpb_ = regs[kBp];
        set_alu(Alu::kDecTwo, Temp::kB);
        word();
        wait_slot();
        regs[kBp] = result();
        set_index(regs[kBp]);
        read(Space::kStack);
        word();
        tmpb_ = regs[kSp];
        word();
        wait_slot();
        regs[kSp] = result();
        set_index(regs[kSp]);
        write(Space::kStack);
        word();
        --count_;
        again = count_ != 0;
        if (again) {
          jump();
        }
      }
    }
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_slot();
    regs[kSp] = result();
    set_index(regs[kSp]);
    write(Space::kStack);
    word();
    sync_operand();
    set_operand(tmpc_);
  }
  word();
  regs[kBp] = tmpc_;
  tmpb_ = regs[kSp];
  set_alu(Alu::kSub, Temp::kA);
  end();
  word();
  regs[kSp] = result();
  finish();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::push_all() {
  word();
  tmpb_ = regs[kSp];
  set_alu(Alu::kDecTwo, Temp::kB);
  word();
  sync_operand();
  {
    const std::uint16_t address = result();
    set_operand(regs[kAx]);
    set_index(address);
  }
  word();
  wait_slot();
  tmpb_ = result();
  write(Space::kStack);
  word();
  sync_operand();
  set_operand(regs[kCx]);
  far_jump();
  for (const Register next : {kDx, kBx, kSp, kBp, kSi, kDi}) {
    word();
    wait_slot();
    tmpb_ = result();
    set_index(tmpb_);
    write(Space::kStack);
    word();
    sync_operand();
    set_operand(regs[next]);
  }
  word();
  wait_slot();
  regs[kSp] = result();
  set_index(regs[kSp]);
  write(Space::kStack);
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::pop_all() {
  const auto next = [this] {
    word();
    wait_slot();
    tmpb_ = result();
    set_index(tmpb_);
    read(Space::kStack);
  };
  word();
  wait_slot();
  set_index(regs[kSp]);
  tmpb_ = regs[kSp];
  read(Space::kStack);
  word();
  set_alu(Alu::kIncTwo, Temp::kB);
  next();
  word();
  regs[kDi] = take_operand();
  far_jump();
  next();
  word();
  tmpb_ = result(); // SP's own word is stepped over
  word();
  regs[kSi] = take_operand();
  next();
  word();
  regs[kBp] = take_operand();
  next();
  word();
  regs[kBx] = take_operand();
  next();
  word();
  regs[kDx] = take_operand();
  next();
  word();
  regs[kCx] = take_operand();
  word();
  regs[kSp] = result();
  word();
  regs[kAx] = take_operand();
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::bound() {
  word();
  {
    const std::uint16_t lower = take_operand();
    tmpa_ = result();
    tmpc_ = lower;
  }
  set_alu(Alu::kIncTwo, Temp::kA);
  word();
  wait_slot();
  count_ = flags_;
  set_index(result());
  read(Space::kData);
  word();
  tmpb_ = read_operand(second_);
  set_alu(Alu::kSub, Temp::kC);
  word();
  (void)result();
  commit_flags();
  word();
  write_flags(count_);
  tmpa_ = read_operand(second_);
  if (alu_less()) {
    jump();
    word();
    tmpa_ = take_operand();
  } else {
    word();
    tmpb_ = take_operand();
    set_alu(Alu::kSub, Temp::kA);
    word();
    (void)result();
    commit_flags();
    word();
    write_flags(count_);
    if (!alu_less()) {
      word();
      end_idle();
      return;
    }
    jump();
  }
  word();
  tmpb_ = 5;
  interrupt_routine(false);
}

// ---- strings ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_input(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    wait_slot();
    set_index(regs[kDx]);
    read(Space::kPort);
    word();
    tmpa_ = direction_step();
    tmpb_ = regs[kDi];
    word();
    wait_slot();
    set_index(regs[kDi]);
    write(Space::kExtra);
    end();
    word();
    regs[kDi] = result();
    finish();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    tmpc_ = direction_step();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kDx]);
  read(Space::kPort);
  idle(1);
  word();
  wait_slot();
  set_index(regs[kDi]);
  tmpb_ = regs[kDi];
  write(Space::kExtra);
  word();
  regs[kDi] = result();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_output(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    wait_slot();
    set_index(regs[kSi]);
    read(Space::kData);
    word();
    tmpa_ = direction_step();
    tmpb_ = regs[kSi];
    word();
    wait_slot();
    set_index(regs[kDx]);
    write(Space::kPort);
    end();
    word();
    regs[kSi] = result();
    finish();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    tmpc_ = direction_step();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kSi]);
  tmpb_ = regs[kSi];
  read(Space::kData);
  word();
  regs[kSi] = result();
  word();
  wait_slot();
  set_index(regs[kDx]);
  write(Space::kPort);
  word();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_move(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    tmpc_ = direction_step();
    tmpb_ = regs[kSi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kSi]);
    read(Space::kData);
    word();
    regs[kSi] = result();
    tmpb_ = regs[kDi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kDi]);
    write(Space::kExtra);
    end();
    word();
    regs[kDi] = result();
    finish();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    tmpc_ = direction_step();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kSi]);
  tmpb_ = regs[kDi];
  read(Space::kData);
  word();
  regs[kDi] = result();
  word();
  wait_slot();
  set_index(tmpb_);
  tmpb_ = regs[kSi];
  write(Space::kExtra);
  word();
  regs[kSi] = result();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_compare(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    tmpc_ = direction_step();
    tmpb_ = regs[kSi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kSi]);
    read(Space::kData);
    word();
    regs[kSi] = result();
    tmpb_ = regs[kDi];
    word();
    wait_slot();
    tmpa_ = result();
    set_index(regs[kDi]);
    read(Space::kExtra);
    word();
    tmpb_ = take_operand();
    word();
    regs[kDi] = tmpa_;
    set_alu(Alu::kSub, Temp::kA);
    word();
    tmpa_ = take_operand();
    end();
    word();
    (void)result();
    commit_flags();
    finish();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    tmpc_ = direction_step();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kDi]);
  tmpb_ = regs[kDi];
  read(Space::kExtra);
  word();
  regs[kDi] = result();
  tmpb_ = regs[kSi];
  word();
  wait_slot();
  {
    const std::uint16_t next = result();
    set_index(regs[kSi]);
    tmpb_ = next;
  }
  read(Space::kData);
  word();
  tmpa_ = take_operand();
  word();
  regs[kSi] = tmpb_;
  set_alu(Alu::kSub, Temp::kA);
  word();
  tmpb_ = take_operand();
  word();
  (void)result();
  commit_flags();
  set_alu(Alu::kAdd, Temp::kC);
  word();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_store(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    tmpc_ = direction_step();
    tmpb_ = regs[kDi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kDi]);
    write(Space::kExtra);
    word();
    set_operand(read_operand(first_));
    end();
    word();
    regs[kDi] = result();
    finish();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    tmpc_ = direction_step();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    set_operand(read_operand(first_));
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kDi]);
  tmpb_ = regs[kDi];
  write(Space::kExtra);
  word();
  regs[kDi] = result();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_load(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    tmpc_ = direction_step();
    tmpb_ = regs[kSi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kSi]);
    read(Space::kData);
    word();
    regs[kSi] = result();
    word();
    write_operand(first_, take_operand());
    end_idle();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    tmpc_ = direction_step();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kSi]);
  tmpb_ = regs[kSi];
  read(Space::kData);
  word();
  regs[kSi] = result();
  word();
  write_operand(first_, take_operand());
  word();
  repeat_or_end();
  if (!resume_) {
    repeat_end();
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::string_scan(bool resumed) {
  if (repeat_prefix_ == 0) {
    word();
    tmpc_ = direction_step();
    tmpb_ = regs[kDi];
    set_alu(Alu::kAdd, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kDi]);
    read(Space::kExtra);
    word();
    regs[kDi] = result();
    set_alu(Alu::kSub, Temp::kA);
    word();
    tmpb_ = read_operand(first_);
    word();
    tmpa_ = take_operand();
    word();
    (void)result();
    commit_flags();
    end_idle();
    return;
  }
  if (!resumed) {
    word();
    count_ = regs[kCx];
    tmpb_ = regs[kCx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    (void)result();
    tmpc_ = direction_step();
    set_alu(Alu::kAdd, Temp::kC);
    word();
    if (alu_zero_) {
      jump();
      repeat_end();
      return;
    }
  }
  word();
  wait_slot();
  set_index(regs[kDi]);
  tmpb_ = regs[kDi];
  read(Space::kExtra);
  word();
  regs[kDi] = result();
  set_alu(Alu::kSub, Temp::kA);
  word();
  tmpb_ = read_operand(first_);
  word();
  tmpa_ = take_operand();
  word();
  (void)result();
  commit_flags();
  set_alu(Alu::kAdd, Temp::kC);
  word();
  repeat_or_end();
  if (!resume_) {
    idle(2);
    repeat_end();
  }
}

// ---- the opcode groups with their own ModR/M decoding ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute_unary_group() {
  switch ((modrm_ >> 3) & 7) {
  case 0: // TEST
  case 1:
    immediate_to(Temp::kB, short_immediate());
    word();
    tmpa_ = read_operand(first_);
    set_alu(Alu::kAnd, Temp::kA);
    end();
    word();
    (void)result();
    commit_flags();
    finish();
    return;
  case 2: // NOT
  case 3: // NEG
    word();
    tmpb_ = read_operand(first_);
    set_decoded_alu(Temp::kB);
    word();
    wait_slot();
    write_operand(first_, result());
    if (decoded_alu_ == Alu::kNeg) {
      commit_flags();
    }
    commit_operand();
    end_idle();
    return;
  case 4: multiply_unsigned(); return;
  case 5:
    word();
    tmpa_ = read_operand(first_);
    tmpb_ = regs[kAx];
    set_alu(Alu::kAbsolute, Temp::kB);
    word();
    multiply_signed();
    return;
  case 6: divide_unsigned(); return;
  default: divide_signed(); return;
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute_step_group() {
  switch ((modrm_ >> 3) & 7) {
  case 0: // INC
  case 1: // DEC
    word();
    tmpb_ = read_operand(first_);
    set_decoded_alu(Temp::kB);
    word();
    wait_slot();
    write_operand(first_, result());
    commit_flags();
    commit_operand();
    end_idle();
    return;
  case 2: { // CALL near, indirect
    word();
    tmpa_ = program_counter();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_flush(false, false);
    const std::uint16_t address = result();
    const std::uint16_t target = read_operand(first_);
    set_index(address);
    flush(target, false, false, false);
    word();
    wait_slot();
    regs[kSp] = result();
    write(Space::kStack);
    word();
    set_operand(tmpa_);
    end_idle();
    return;
  }
  case 3: // CALL far, indirect
    word();
    tmpb_ = result();
    suspend();
    word();
    tmpa_ = take_operand();
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    wait_slot();
    set_index(result());
    read(Space::kData);
    word();
    tmpb_ = take_operand();
    far_call();
    return;
  case 4: // JMP near, indirect
    word();
    wait_flush(true, false);
    flush(read_operand(first_), false, false, true);
    end_idle();
    return;
  case 5: { // JMP far, indirect
    word();
    const std::uint16_t offset = take_operand();
    tmpa_ = result();
    tmpb_ = offset;
    set_alu(Alu::kIncTwo, Temp::kA);
    word();
    wait_slot();
    set_index(result());
    suspend();
    read(Space::kData);
    word();
    set_segment(kCs, take_operand(), true);
    word();
    wait_flush(true, false);
    flush(tmpb_, false, false, true);
    end_idle();
    return;
  }
  default: { // PUSH
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    regs[kSp] = result();
    word();
    wait_slot();
    const std::uint16_t address = result();
    set_operand(read_operand(first_));
    set_index(address);
    write(Space::kStack);
    end_idle();
    return;
  }
  }
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::run_entry() {
  const Entry entry = entry_;
  switch (entry) {
  case Entry::kTrap:
  case Entry::kNmi:
    word();
    tmpb_ = entry == Entry::kTrap ? 1 : 2;
    suspend();
    word();
    interrupt_routine(false);
    return;
  case Entry::kInterrupt: {
    const auto acknowledge = [this] {
      Transfer transfer;
      transfer.bytes = 2;
      transfer.segment = kCs;
      transfer.acknowledge = true;
      word_ = true;
      begin_request(transfer, 2);
    };
    word();
    wait_slot();
    if constexpr (kWordBus) {
      set_index(0);
      suspend();
      acknowledge();
      word();
      tmpb_ = take_operand();
      word();
      wait_slot();
      set_index(0);
      acknowledge();
      word();
      tmpb_ = take_operand();
    } else {
      // Both acknowledge cycles are one word transfer here: the vector is its high byte.
      tmpc_ = regs[kAx];
      suspend();
      acknowledge();
      word();
      regs[kAx] = take_operand();
      word();
      tmpb_ = extended(swapped_ax());
      word();
      regs[kAx] = tmpc_;
    }
    interrupt_routine(false);
    return;
  }
  case Entry::kReset:
  default:
    word();
    segments[kDs] = 0;
    tmpb_ = 0;
    set_alu(Alu::kPass, Temp::kA);
    word();
    write_flags(0);
    suspend();
    word();
    set_segment(kCs, 0xFFFF);
    word();
    wait_flush(false, false);
    flush(0, false, false, false);
    word();
    segments[kEs] = 0;
    flags_ |= kModeFlag;
    end();
    word();
    segments[kSs] = 0;
    finish();
    return;
  }
}

// ---- the opcodes ----

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute(bool resumed) {
  using v30_detail::in;
  if (extended_) {
    execute_extended();
    return;
  }
  if (opcode_ < 0x40 && (opcode_ & 7) < 6) {
    if ((opcode_ & 7) < 4) {
      word();
      tmpb_ = read_operand(first_);
      tmpa_ = read_operand(second_);
      set_decoded_alu(Temp::kA);
      word();
      wait_slot();
      write_operand(first_, result());
      commit_flags();
      commit_operand();
      end_idle();
      return;
    }
    immediate_to(Temp::kA, short_immediate());
    word();
    // B is taken in the first step, but nothing else can change AX meanwhile.
    tmpb_ = read_operand(first_);
    set_decoded_alu(Temp::kA);
    end();
    word();
    write_operand(first_, result());
    commit_flags();
    finish();
    return;
  }

  switch (opcode_) {
  case 0x06:
  case 0x0E:
  case 0x16:
  case 0x1E: { // PUSH segment
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_slot();
    const std::uint16_t address = result();
    decoded_alu_ = Alu::kPass;
    set_operand(read_operand(second_));
    set_index(address);
    write(Space::kStack);
    word();
    regs[kSp] = result();
    end_idle();
    return;
  }
  case 0x07:
  case 0x17:
  case 0x1F: // POP segment
    word();
    wait_slot();
    set_index(regs[kSp]);
    read(Space::kStack);
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    regs[kSp] = result();
    word();
    decoded_alu_ = Alu::kPass;
    write_operand(second_, take_operand());
    end_idle();
    return;

  case 0x27: // DAA
  case 0x2F: // DAS
    word();
    tmpb_ = extended(regs[kAx]);
    set_alu(Alu::kAdjustDecimal, Temp::kB);
    word();
    tmpa_ = adjustment();
    set_alu(opcode_ == 0x27 ? Alu::kAdd : Alu::kSub, Temp::kA);
    end();
    word();
    set_reg8(0, result());
    commit_flags();
    finish();
    return;
  case 0x37: // AAA
  case 0x3F: // AAS
    word();
    tmpb_ = extended(regs[kAx]);
    set_alu(Alu::kAdjustAscii, Temp::kB);
    word();
    tmpa_ = adjustment();
    set_alu(opcode_ == 0x37 ? Alu::kAdd : Alu::kSub, Temp::kA);
    word();
    set_reg8(0, result());
    commit_flags();
    set_alu(opcode_ == 0x37 ? Alu::kInc : Alu::kDec, Temp::kB);
    word();
    tmpb_ = swapped_ax();
    if (alu_carry()) {
      word();
      set_reg8(4, result());
    } else {
      jump();
    }
    word();
    end_idle();
    return;

  case 0x60: push_all(); return;
  case 0x61: pop_all(); return;
  case 0x62: bound(); return;
  case 0x63: // no routine of its own: the microcode runs on through empty words
    idle(48);
    [[fallthrough]];
  case 0x66: // FPO2
  case 0x67:
    word();
    end_idle();
    return;
  case 0x68: { // PUSH immediate
    word();
    tmpa_ = immediate_byte();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (immediate_byte() << 8));
    word();
    wait_slot();
    const std::uint16_t address = result();
    set_operand(tmpa_);
    set_index(address);
    write(Space::kStack);
    word();
    regs[kSp] = result();
    end_idle();
    return;
  }
  case 0x69: // IMUL by an immediate
  case 0x6B:
    immediate_to(Temp::kB, short_immediate());
    word();
    tmpa_ = read_operand(first_);
    set_alu(Alu::kAbsolute, Temp::kB);
    word();
    multiply_signed();
    return;
  case 0x6A: // PUSH a sign-extended byte
    word();
    tmpa_ = immediate_byte();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_slot();
    regs[kSp] = result();
    set_index(regs[kSp]);
    write(Space::kStack);
    word();
    tmpb_ = extended(tmpa_);
    end();
    word();
    set_operand(tmpb_);
    finish();
    return;

  case 0x6C:
  case 0x6D: string_input(resumed); return;
  case 0x6E:
  case 0x6F: string_output(resumed); return;
  case 0xA4:
  case 0xA5: string_move(resumed); return;
  case 0xA6:
  case 0xA7: string_compare(resumed); return;
  case 0xAA:
  case 0xAB: string_store(resumed); return;
  case 0xAC:
  case 0xAD: string_load(resumed); return;
  case 0xAE:
  case 0xAF: string_scan(resumed); return;

  case 0x80:
  case 0x81:
  case 0x82:
  case 0x83: // arithmetic with an immediate
    immediate_to(Temp::kB, short_immediate());
    word();
    tmpa_ = tmpb_;
    set_decoded_alu(Temp::kA);
    word();
    tmpb_ = read_operand(first_);
    word();
    wait_slot();
    write_operand(first_, result());
    commit_flags();
    commit_operand();
    end_idle();
    return;
  case 0x84:
  case 0x85: // TEST
    word();
    tmpa_ = read_operand(first_);
    tmpb_ = read_operand(second_);
    set_alu(Alu::kAnd, Temp::kA);
    end();
    word();
    (void)result();
    commit_flags();
    finish();
    return;
  case 0x86:
  case 0x87: // XCHG
    word();
    tmpa_ = read_operand(first_);
    tmpb_ = read_operand(second_);
    word();
    wait_slot();
    write_operand(second_, tmpa_);
    commit_operand();
    end();
    word();
    write_operand(first_, tmpb_);
    finish();
    return;
  case 0x88:
  case 0x89:
  case 0x8A:
  case 0x8B: // MOV
    word();
    tmpa_ = read_operand(second_);
    word();
    wait_slot();
    write_operand(first_, tmpa_);
    commit_operand();
    end_idle();
    return;
  case 0x8C:
  case 0x8E: // MOV with a segment register
    word();
    wait_slot();
    write_operand(first_, read_operand(second_));
    commit_operand();
    end_idle();
    return;
  case 0x8D: // LEA
    word();
    end();
    word();
    write_operand(second_, result());
    finish();
    return;
  case 0x8F: // POP to memory
    word();
    tmpa_ = result();
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpb_ = regs[kSp];
    read(Space::kStack);
    word();
    if (read_count_ > 0) {
      latch_operand();
    } else if ((request_pending_ && !active_.write) || (request_queued_ && !queued_.write)) {
      operand_latch_pending_ = true;
    }
    regs[kSp] = result();
    set_alu(Alu::kPass, Temp::kA);
    word();
    wait_slot();
    set_index(result());
    commit_operand();
    end_idle();
    return;

  case 0x98: // CBW
    word();
    tmpb_ = extended(regs[kAx]);
    end();
    word();
    regs[kAx] = tmpb_;
    finish();
    return;
  case 0x99: // CWD
    word();
    regs[kDx] = 0;
    tmpb_ = regs[kAx];
    word();
    if (negative(tmpb_)) {
      word();
      regs[kDx] = 0xFFFF;
    } else {
      jump();
    }
    word();
    end_idle();
    return;
  case 0x9A: // CALL far
    immediate_word(Temp::kA);
    immediate_word(Temp::kB);
    far_call();
    return;
  case 0x9B: // POLL
    word();
    if (!busy_pin_) {
      word();
      end_idle();
      return;
    }
    jump();
    word();
    if (!interrupt_waiting(instruction_trap_)) {
      word();
      jump();
      resume_ = true; // and look at the pin again
      return;
    }
    jump();
    word();
    suspend();
    word();
    tmpb_ = program_counter();
    set_alu(Alu::kDec, Temp::kB);
    branch_relative();
    return;
  case 0x9C: { // PUSHF
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_slot();
    const std::uint16_t address = result();
    set_operand(flags_);
    set_index(address);
    write(Space::kStack);
    end();
    word();
    regs[kSp] = result();
    finish();
    return;
  }
  case 0x9D: // POPF
    word();
    wait_slot();
    set_index(regs[kSp]);
    read(Space::kStack);
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    write_flags(take_operand());
    end();
    word();
    regs[kSp] = result();
    finish();
    return;
  case 0x9E: // SAHF
    word();
    tmpa_ = static_cast<std::uint8_t>(swapped_ax());
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (flags_ & 0xFF00));
    end();
    word();
    write_flags(tmpa_);
    finish();
    return;
  case 0x9F: // LAHF
    word();
    set_reg8(4, flags_);
    end_idle();
    return;

  case 0xA0:
  case 0xA1: // MOV AL/AX, memory
    immediate_word(Temp::kB);
    word();
    wait_slot();
    set_index(tmpb_);
    read(Space::kData);
    word();
    write_operand(first_, take_operand());
    end_idle();
    return;
  case 0xA2:
  case 0xA3:
    immediate_word(Temp::kB);
    word();
    wait_slot();
    set_index(tmpb_);
    write(Space::kData);
    end();
    word();
    set_operand(read_operand(first_));
    finish();
    return;
  case 0xA8:
  case 0xA9: // TEST with an immediate
    immediate_to(Temp::kA, short_immediate());
    word();
    tmpb_ = regs[kAx];
    set_alu(Alu::kAnd, Temp::kA);
    end();
    word();
    (void)result();
    commit_flags();
    finish();
    return;

  case 0xC0:
  case 0xC1: // a shift by an immediate
    word();
    tmpa_ = immediate_byte();
    set_alu(Alu::kPass, Temp::kA);
    word();
    tmpb_ = read_operand(first_);
    word();
    (void)result();
    count_ = tmpa_;
    set_alu(Alu::kPass, Temp::kB);
    word();
    shift_by_count();
    return;
  case 0xC2: // RET n
    immediate_word(Temp::kB);
    set_alu(Alu::kIncTwo, Temp::kA);
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    idle(1);
    word();
    tmpa_ = result();
    set_alu(Alu::kAdd, Temp::kA);
    word();
    regs[kSp] = result();
    word();
    wait_flush(true, true);
    flush(take_operand(), true, false, true);
    end_idle();
    return;
  case 0xC3: // RET
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    word();
    set_alu(Alu::kIncTwo, Temp::kA);
    word();
    regs[kSp] = result();
    word();
    wait_flush(true, true);
    flush(take_operand(), true, false, true);
    end_idle();
    return;
  case 0xC4:
  case 0xC5: { // LES, LDS
    word();
    const std::uint16_t offset = take_operand();
    const std::uint16_t address = result();
    write_operand(second_, offset);
    tmpb_ = address;
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    wait_slot();
    set_index(result());
    read(Space::kData);
    word();
    set_segment(opcode_ == 0xC4 ? kEs : kDs, take_operand());
    end_idle();
    return;
  }
  case 0xC6:
  case 0xC7: // MOV an immediate
    immediate_to(Temp::kB, short_immediate());
    word();
    wait_slot();
    write_operand(first_, tmpb_);
    commit_operand();
    end_idle();
    return;
  case 0xC8: enter(); return;
  case 0xC9: // LEAVE
    word();
    wait_slot();
    set_index(regs[kBp]);
    tmpb_ = regs[kBp];
    read(Space::kStack);
    word();
    tmpa_ = 2;
    set_alu(Alu::kAdd, Temp::kA);
    word();
    regs[kSp] = result();
    word();
    regs[kBp] = take_operand();
    end_idle();
    return;
  case 0xCA: // RETF n
    immediate_word(Temp::kB);
    set_alu(Alu::kIncTwo, Temp::kA);
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    idle(1);
    word();
    wait_slot();
    tmpa_ = result();
    set_index(tmpa_);
    read(Space::kStack);
    word();
    tmpa_ = result();
    far_return();
    return;
  case 0xCB: // RETF
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    word();
    tmpb_ = 0;
    set_alu(Alu::kIncTwo, Temp::kA);
    word();
    wait_slot();
    tmpa_ = result();
    set_index(tmpa_);
    read(Space::kStack);
    word();
    tmpa_ = result();
    far_return();
    return;
  case 0xCC: // INT 3
    word();
    tmpb_ = 3;
    suspend();
    word();
    interrupt_routine(false);
    return;
  case 0xCD: // INT n
    word();
    tmpb_ = immediate_byte();
    interrupt_routine(false);
    return;
  case 0xCE: // INTO
    word();
    tmpb_ = 4;
    if ((flags_ & x86::kOverflow) == 0) {
      word();
      end_idle();
      return;
    }
    jump();
    word();
    interrupt_routine(false);
    return;
  case 0xCF: // IRET
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    word();
    return_from_interrupt();
    return;

  case 0xD0:
  case 0xD1: // a shift by one
    word();
    count_ = 1;
    word();
    tmpb_ = read_operand(first_);
    set_alu(Alu::kPass, Temp::kB);
    word();
    tmpb_ = result();
    (void)repeat_alu(decoded_alu_, Temp::kB, true);
    word();
    wait_slot();
    write_operand(first_, result());
    commit_operand();
    end_idle();
    return;
  case 0xD2:
  case 0xD3: // a shift by CL
    word();
    tmpb_ = read_operand(first_);
    set_alu(Alu::kPass, Temp::kA);
    word();
    tmpa_ = static_cast<std::uint8_t>(regs[kCx]);
    word();
    (void)result();
    count_ = tmpa_;
    set_alu(Alu::kPass, Temp::kB);
    word();
    shift_by_count();
    return;
  case 0xD4: // AAM: divides by its operand, and takes a zero without a trap
    word();
    tmpc_ = immediate_byte();
    tmpa_ = regs[kAx];
    word();
    tmpb_ = 0;
    word();
    count_ = 8;
    set_alu(Alu::kSub, Temp::kC);
    do {
      word();
      tmpb_ = result();
    } while (repeat_divide());
    word();
    tmpb_ = result();
    finish_divide();
    word();
    set_reg8(4, tmpa_);
    set_alu(Alu::kPass, Temp::kB);
    end();
    word();
    set_reg8(0, result());
    commit_flags();
    finish();
    return;
  case 0xD5: // AAD: multiplies by ten, whatever its operand
    word();
    (void)immediate_byte();
    tmpa_ = swapped_ax();
    word();
    tmpb_ = swapped_ax();
    set_alu(Alu::kAdd, Temp::kB);
    word();
    tmpb_ = result();
    word();
    tmpb_ = result();
    set_alu(Alu::kAdd, Temp::kA);
    word();
    tmpb_ = result();
    set_alu(Alu::kAdd, Temp::kB);
    word();
    tmpb_ = result();
    word();
    set_reg8(4, 0);
    tmpa_ = regs[kAx];
    set_alu(Alu::kAdd, Temp::kA);
    end();
    word();
    set_reg8(0, result());
    commit_flags();
    finish();
    return;
  case 0xD6: // runs on into XLAT
    idle(16);
    [[fallthrough]];
  case 0xD7: // XLAT
    word();
    tmpa_ = static_cast<std::uint8_t>(regs[kAx]);
    tmpb_ = regs[kBx];
    word();
    wait_slot();
    set_index(result()); // added in 16 bits, though the transfer is a byte
    read(Space::kData);
    word();
    set_reg8(0, take_operand());
    end_idle();
    return;

  case 0xE0:
  case 0xE1: // LOOPNE, LOOPE
    word();
    count_ = regs[kCx];
    idle(1);
    word();
    tmpa_ = immediate_byte();
    if (!repeat_again(interrupt_waiting(false))) {
      word();
      end();
      word();
      regs[kCx] = count_;
      finish();
      return;
    }
    jump();
    word();
    regs[kCx] = count_;
    word();
    tmpb_ = extended(tmpa_);
    suspend();
    word();
    tmpa_ = program_counter();
    set_alu(Alu::kAdd, Temp::kA);
    branch_relative();
    return;
  case 0xE2: // LOOP
  case 0xE3: // JCXZ
    word();
    tmpa_ = immediate_byte();
    tmpb_ = regs[kCx];
    set_alu(opcode_ == 0xE2 ? Alu::kDec : Alu::kPass, Temp::kB);
    word();
    {
      const std::uint16_t value = result();
      if (opcode_ == 0xE2) {
        regs[kCx] = value;
      }
    }
    word();
    count_ = regs[kCx];
    if (alu_zero_ == (opcode_ == 0xE2)) {
      word();
      end();
      word();
      regs[kCx] = count_;
      finish();
      return;
    }
    jump();
    word();
    tmpb_ = extended(tmpa_);
    suspend();
    word();
    tmpa_ = program_counter();
    set_alu(Alu::kAdd, Temp::kA);
    branch_relative();
    return;
  case 0xE4:
  case 0xE5: // IN from an immediate port
    word();
    tmpa_ = immediate_byte();
    word();
    wait_slot();
    set_index(tmpa_);
    read(Space::kPort);
    word();
    write_operand(first_, take_operand());
    end_idle();
    return;
  case 0xE6:
  case 0xE7: { // OUT
    word();
    tmpa_ = immediate_byte();
    set_alu(Alu::kPass, Temp::kA);
    word();
    wait_slot();
    const std::uint16_t address = result();
    set_operand(read_operand(first_));
    set_index(address);
    write(Space::kPort);
    end_idle();
    return;
  }
  case 0xE8: // CALL near
    word();
    tmpa_ = immediate_byte();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (immediate_byte() << 8));
    word();
    regs[kSp] = result();
    set_index(regs[kSp]);
    suspend();
    word();
    tmpb_ = program_counter();
    set_alu(Alu::kAdd, Temp::kA);
    word();
    wait_flush(false, false);
    flush(result(), false, true, false);
    word();
    wait_slot();
    set_operand(tmpb_);
    write(Space::kStack);
    end_idle();
    return;
  case 0xE9: // JMP near
    word();
    tmpb_ = extended(immediate_byte());
    set_alu(Alu::kAdd, Temp::kA);
    word();
    tmpb_ = static_cast<std::uint16_t>((tmpb_ & 0xFF) | (immediate_byte() << 8));
    jump();
    word();
    tmpa_ = program_counter();
    suspend();
    branch_relative();
    return;
  case 0xEA: // JMP far
    immediate_word(Temp::kB);
    immediate_word(Temp::kA);
    word();
    set_segment(kCs, tmpa_);
    suspend();
    word();
    wait_flush(true, false);
    flush(tmpb_, false, false, true);
    end_idle();
    return;
  case 0xEB: // JMP short
    word();
    tmpb_ = extended(immediate_byte());
    set_alu(Alu::kAdd, Temp::kA);
    word();
    suspend();
    word();
    tmpa_ = program_counter();
    branch_relative();
    return;
  case 0xEC:
  case 0xED: // IN from DX
    word();
    wait_slot();
    set_index(regs[kDx]);
    read(Space::kPort);
    word();
    write_operand(first_, take_operand());
    end_idle();
    return;
  case 0xEE:
  case 0xEF: // OUT to DX
    word();
    wait_slot();
    set_index(regs[kDx]);
    write(Space::kPort);
    end();
    word();
    set_operand(read_operand(first_));
    finish();
    return;

  case 0xF6:
  case 0xF7: execute_unary_group(); return;
  case 0xFE:
  case 0xFF: execute_step_group(); return;
  default: break;
  }

  if (in(opcode_, 0x40, 0x4F)) { // INC, DEC
    word();
    tmpb_ = read_operand(first_);
    set_decoded_alu(Temp::kB);
    end();
    word();
    write_operand(first_, result());
    commit_flags();
    finish();
  } else if (in(opcode_, 0x50, 0x57)) { // PUSH
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    wait_slot();
    regs[kSp] = result();
    set_index(regs[kSp]);
    write(Space::kStack);
    end();
    word();
    set_operand(read_operand(first_));
    finish();
  } else if (in(opcode_, 0x58, 0x5F)) { // POP
    word();
    wait_slot();
    set_index(regs[kSp]);
    read(Space::kStack);
    word();
    tmpb_ = regs[kSp];
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    regs[kSp] = result();
    word();
    write_operand(first_, take_operand());
    end_idle();
  } else if (in(opcode_, 0x70, 0x7F)) { // conditional jumps
    word();
    tmpb_ = extended(immediate_byte());
    set_alu(Alu::kAdd, Temp::kA);
    word();
    if (!condition(opcode_ & 15)) {
      word();
      end_idle();
      return;
    }
    jump();
    word();
    tmpa_ = program_counter();
    suspend();
    branch_relative();
  } else if (in(opcode_, 0x90, 0x97)) { // XCHG with AX
    word();
    tmpb_ = read_operand(first_);
    tmpa_ = regs[kAx];
    word();
    write_operand(first_, tmpa_);
    end();
    word();
    regs[kAx] = tmpb_;
    finish();
  } else if (in(opcode_, 0xB0, 0xBF)) { // MOV a register, an immediate
    immediate_to(Temp::kB, short_immediate());
    word();
    write_operand(first_, tmpb_);
    end_idle();
  } else { // D8-DF: the coprocessor's
    if constexpr (requires { link_.escape(opcode_, modrm_, bus_address_); }) {
      const std::uint32_t segment =
          segment_override_ != 0xFF ? segments[segment_override_] : segments[default_segment_];
      link_.escape(opcode_, modrm_, (modrm_ & 0xC0) == 0xC0 ? 0 : ((segment << 4) + address_) & 0xFFFFF);
    }
    word();
    end_idle();
  }
}

} // namespace vitrine::devices
