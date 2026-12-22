// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2025-2026 Andrew Jenner, Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_808X/GeneratedCpu.h @ 8b6cb28 (github.com/dbalsom/XTCE-Blue): the loader
//   (when opcodes and interrupts are taken) and the ALU
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors (see i8086.h).

// The 8086's execution unit: the loader, the ALU and the instructions. Included by i8086.h.
//
// The instructions are written after the 8086's microcode, one line of which takes one clock: a routine does a line's
// work and then calls next_clock(). The hexadecimal numbers in the comments are the line numbers of Andrew Jenner's
// disassembly ("8086 microcode disassembled", reenigne.org, 2020), so that the two can be read side by side. The
// microcode's own rules, which explain the clocks here:
//   - a jump, call or return that is taken costs one clock more (take_jump());
//   - a line that needs a byte of the instruction waits until the queue has one;
//   - RNI ends an instruction: the next opcode is taken from the queue in the same clock;
//   - NX on the line before the last lets it be taken a clock earlier (next_last()).

#pragma once

namespace vitrine::devices {

// ---- The loader ----------------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
bool I808x<Link, kWordBus>::accept_interrupt() {
  if (!boundary_checked_) {
    // Judged once at each boundary, even if the opcode has to be waited for.
    boundary_enabled_ = interrupts_enabled_;
    boundary_inhibited_ = inhibit_next_;
    inhibit_next_ = false;
    boundary_checked_ = true;
  }
  if (boundary_inhibited_) {
    return false;
  }
  if (nmi_latched_) {
    nmi_latched_ = false;
    entry_ = Entry::kNmi;
  } else if (boundary_enabled_ && intr_line_) {
    entry_ = Entry::kInterrupt;
  } else if (trap_pending_) {
    entry_ = Entry::kTrap;
  } else {
    return false;
  }
  // Entering an NMI's or INTR's handler can itself be single-stepped; INT 1 uses the trap up.
  trap_pending_ = entry_ != Entry::kTrap && (flags_ & x86::kTrap) != 0;
  next_ip_ = static_cast<std::uint16_t>(fetch_ip_ - queue_bytes_);
  return true;
}

// "First clock": an interrupt is accepted, or the next opcode leaves the queue. False while the queue is empty.
template <class Link, bool kWordBus>
bool I808x<Link, kWordBus>::load_opcode() {
  if (!after_prefix_ && accept_interrupt()) {
    return true;
  }
  if (queue_bytes_ == 0) {
    return false;
  }
  if (!after_prefix_) {
    next_ip_ = static_cast<std::uint16_t>(fetch_ip_ - queue_bytes_);
    trap_pending_ = (flags_ & x86::kTrap) != 0; // this instruction will be followed by INT 1
  }
  next_opcode_ = take_queue_byte(1);
  return true;
}

// NX: this is the last line but one, so the next opcode may be taken now.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::next_last() {
  overlapped_ = load_opcode();
  next_clock();
}

// NX, or WB,NX: only when no memory write is still to come.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::next_last_unless_memory() {
  if (memory_ && rm_is_destination_) {
    next_clock();
  } else {
    next_last();
  }
}

// RNI: the instruction is over once the next opcode is taken.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::finish() {
  if (!overlapped_) {
    while (!load_opcode()) {
      next_clock();
    }
  }
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::start_instruction() {
  if (!after_prefix_) {
    overridden_ = false;
    repeat_ = false;
    repeat_not_equal_ = false;
    if (lock_) {
      lock_ = false;
      if constexpr (requires { link_.lock(false); }) {
        link_.lock(false);
      }
    }
  }
  after_prefix_ = false;
  opcode_ = next_opcode_;
}

// Prefixes, the flag instructions and HLT are done by the decoder, without microcode, in one clock.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::run_unmicrocoded() {
  start_instruction();
  switch (opcode_) {
  case 0x26: // ES: CS: SS: DS:
  case 0x2E:
  case 0x36:
  case 0x3E:
    overridden_ = true;
    override_ = static_cast<Segment>((opcode_ >> 3) & 3);
    after_prefix_ = true;
    return;
  case 0xF0: // LOCK, and its alias
  case 0xF1:
    lock_starting_ = true;
    after_prefix_ = true;
    return;
  case 0xF2: // REPNE, REP
  case 0xF3:
    repeat_ = true;
    repeat_not_equal_ = opcode_ == 0xF2;
    after_prefix_ = true;
    return;
  case 0xF4: // HLT
    halted_ = true;
    halt_starting_ = true;
    break;
  default: // CMC CLC STC CLI STI CLD STD
    flag_opcode_ = opcode_;
    break;
  }
  boundary_checked_ = false;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::step() {
  if (halted_) {
    next_clock();
    if (accept_interrupt()) { // a pending single step ends HLT too
      halted_ = false;
    }
    return;
  }
  if (!opcode_loaded_) {
    // The first step after a reset or a jump from outside.
    opcode_loaded_ = true;
    if (entry_ == Entry::kReset) {
      run_reset();
      finish();
      return;
    }
    finish();
    if (entry_ != Entry::kNone) {
      return;
    }
  }

  if (repeat_loop_ != Repeat::kNo) {
    switch (repeat_loop_) {
    case Repeat::kMove: string_move(true); break;
    case Repeat::kCompare: string_compare(true); break;
    case Repeat::kWait: wait_for_test(); break;
    default: string_store(true); break;
    }
    if (repeat_loop_ == Repeat::kNo) {
      finish();
    }
    return;
  }

  if constexpr (requires { link_.instruction_start(std::uint16_t{}, std::uint16_t{}, true); }) {
    if (entry_ == Entry::kNone) {
      link_.instruction_start(segments[kCs], next_ip_, interrupt_taken_);
    }
  }
  if (!overlapped_) {
    next_clock();
  }
  overlapped_ = false;
  interrupt_taken_ = entry_ != Entry::kNone;
  if (interrupt_taken_) {
    run_interrupt();
    finish();
    return;
  }

  constexpr auto kUnmicrocoded = [](std::uint8_t opcode) {
    return (opcode & 0xE7) == 0x26 || (opcode >= 0xF0 && opcode <= 0xF5) || (opcode >= 0xF8 && opcode <= 0xFD);
  };
  while (kUnmicrocoded(next_opcode_)) {
    run_unmicrocoded();
    if (halted_) {
      return;
    }
    next_clock();
    finish();
    if (!after_prefix_) {
      return;
    }
    next_clock();
  }

  constexpr auto kHasModrm = [](std::uint8_t opcode) {
    return (opcode < 0x40 && (opcode & 0x04) == 0) || (opcode >= 0x80 && opcode <= 0x8F) ||
           (opcode >= 0xC4 && opcode <= 0xC7) || (opcode >= 0xD0 && opcode <= 0xD3) ||
           (opcode >= 0xD8 && opcode <= 0xDF) || (opcode & 0xF6) == 0xF6;
  };
  const bool has_modrm = kHasModrm(next_opcode_);
  if (has_modrm) {
    modrm_ = queue_read();
  } else {
    modrm_ = 0;
  }
  start_instruction();
  boundary_checked_ = false;
  memory_ = has_modrm && (modrm_ & 0xC0) != 0xC0;
  port_ = (opcode_ & 0xF4) == 0xE4;
  address_segment_ = kDs;
  rm_is_destination_ = (opcode_ & 0x02) == 0 || opcode_ >= 0x90 || (opcode_ >= 0x80 && opcode_ < 0x88) ||
                       opcode_ == 0x8F;
  word_ = true;
  if (opcode_ < 0x40) {
    word_ = (opcode_ & 0x07) >= 6 ? (opcode_ & 0xE0) == 0 : (opcode_ & 0x01) != 0;
  } else if ((opcode_ >= 0x80 && opcode_ < 0x8C) || (opcode_ >= 0xA0 && opcode_ < 0xB0) || opcode_ == 0xC6 ||
             (opcode_ >= 0xD0 && opcode_ < 0xD8) || port_ || (opcode_ & 0xF6) == 0xF6) {
    word_ = (opcode_ & 0x01) != 0 && opcode_ < 0xD4;
    if (opcode_ >= 0xE4) {
      word_ = (opcode_ & 0x01) != 0;
    }
  } else if (opcode_ >= 0xB0 && opcode_ < 0xB8) {
    word_ = false;
  }
  // POP and MOV to a segment register hold every interrupt off for one instruction, so that SS and SP can be loaded
  // together (Ken Shirriff, "A bug fix in the 8086 microprocessor").
  if (opcode_ == 0x8E || (opcode_ & 0xE7) == 0x07) {
    inhibit_next_ = true;
  }
  load_alu_flags();
  next_clock();
  if (memory_) {
    next_clock();
    effective_address();
  } else if ((opcode_ & 0xF6) == 0xF6) {
    next_clock(); // the groups' second look-up
  }
  execute();
  if (repeat_loop_ == Repeat::kNo) {
    finish();
  }
}

// ---- The ALU -------------------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::load_alu_flags() {
  const std::uint16_t value = flags();
  alu_carry_ = (value & x86::kCarry) != 0;
  alu_overflow_ = (value & x86::kOverflow) != 0;
  alu_parity_ = static_cast<std::uint8_t>(value & x86::kParity);
  alu_sign_ = (value & x86::kSign) != 0;
  alu_zero_ = (value & x86::kZero) != 0;
  alu_auxiliary_ = (value & x86::kAuxiliary) != 0;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::commit_alu_flags() {
  std::uint32_t value = flags() & ~x86::kArithmeticFlags;
  value |= alu_overflow_ ? x86::kOverflow : 0;
  value |= alu_sign_ ? x86::kSign : 0;
  value |= alu_zero_ ? x86::kZero : 0;
  value |= alu_auxiliary_ ? x86::kAuxiliary : 0;
  value |= alu_parity_;
  value |= alu_carry_ ? x86::kCarry : 0;
  eu_flags_ = static_cast<std::uint16_t>(value);
  eu_flags_pending_ = true;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::set_result_flags(std::uint32_t value) {
  alu_parity_ = x86::kParityFlag[value & 0xFF];
  alu_zero_ = (value & operand_mask()) == 0;
  alu_sign_ = (value & top_bit()) != 0;
  alu_nonzero_ = (value & 0xFFFF) != 0;
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_add(std::uint32_t a, std::uint32_t b, bool carry_in) {
  const std::uint32_t result = a + b + (carry_in ? 1 : 0);
  const std::uint32_t carries = a ^ b ^ result;
  set_result_flags(result);
  alu_carry_ = (carries & (top_bit() << 1)) != 0;
  alu_auxiliary_ = (carries & 0x10) != 0;
  alu_overflow_ = ((result ^ a) & (result ^ b) & top_bit()) != 0;
  return static_cast<std::uint16_t>(result);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_subtract(std::uint32_t a, std::uint32_t b, bool borrow_in, bool keep_carry) {
  const std::uint32_t result = a - b - (borrow_in ? 1 : 0);
  const std::uint32_t borrows = a ^ b ^ result;
  set_result_flags(result);
  if (!keep_carry) {
    alu_carry_ = (borrows & (top_bit() << 1)) != 0;
  }
  alu_auxiliary_ = (borrows & 0x10) != 0;
  alu_overflow_ = ((a ^ b) & (result ^ a) & top_bit()) != 0;
  return static_cast<std::uint16_t>(result);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_increment(std::uint32_t a) {
  const std::uint32_t result = a + 1;
  set_result_flags(result);
  alu_overflow_ = ((result ^ a) & (result ^ 1) & top_bit()) != 0;
  alu_auxiliary_ = ((result ^ a ^ 1) & 0x10) != 0;
  return static_cast<std::uint16_t>(result);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_decrement(std::uint32_t a) {
  const std::uint32_t result = a - 1;
  set_result_flags(result);
  alu_overflow_ = ((a ^ 1) & (result ^ a) & top_bit()) != 0;
  alu_auxiliary_ = ((result ^ a ^ 1) & 0x10) != 0;
  return static_cast<std::uint16_t>(result);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_logic(std::uint32_t value) {
  set_result_flags(value);
  alu_carry_ = false;
  alu_overflow_ = false;
  alu_auxiliary_ = false;
  return static_cast<std::uint16_t>(value);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_pass(std::uint32_t value) {
  set_result_flags(value);
  alu_auxiliary_ = false;
  return static_cast<std::uint16_t>(value);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_not(std::uint32_t value) {
  alu_carry_ = false;
  alu_overflow_ = false;
  return static_cast<std::uint16_t>(~value);
}

// The 8086 shifts its upper lane too when the operand is a byte, and gives both lanes the bit that comes in.
template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::shifted_right(std::uint32_t value, bool incoming) const {
  if (word_) {
    return static_cast<std::uint16_t>((value >> 1) | (incoming ? 0x8000U : 0U));
  }
  if constexpr (kWordBus) {
    return static_cast<std::uint16_t>(((value >> 1) & 0xFF7F) | (incoming ? 0x8080U : 0U));
  } else {
    return static_cast<std::uint16_t>(((value & 0xFF) >> 1) | (incoming ? 0x80U : 0U));
  }
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_rotate_left_carry(std::uint32_t value) {
  const std::uint32_t result = (value << 1) | (alu_carry_ ? 1U : 0U);
  alu_carry_ = (value & top_bit()) != 0;
  alu_overflow_ = ((result ^ value) & top_bit()) != 0;
  return static_cast<std::uint16_t>(result);
}

template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu_rotate_right_carry(std::uint32_t value) {
  const std::uint16_t result = shifted_right(value, alu_carry_);
  alu_carry_ = (value & 1) != 0;
  alu_overflow_ = ((result ^ value) & top_bit()) != 0;
  return result;
}

// The operation that the opcode or the ModR/M byte selects (the microcode's XI). `b` is only used by the first eight.
template <class Link, bool kWordBus>
std::uint16_t I808x<Link, kWordBus>::alu(std::uint8_t operation, std::uint32_t a, std::uint32_t b) {
  const auto shifted = [this, a](std::uint32_t result, bool carry) {
    alu_carry_ = carry;
    alu_overflow_ = ((result ^ a) & top_bit()) != 0;
    return static_cast<std::uint16_t>(result);
  };
  const bool top = (a & top_bit()) != 0;
  const bool low = (a & 1) != 0;
  switch (operation) {
  case kAdd: return alu_add(a, b, false);
  case kOr: return alu_logic(a | b);
  case kAdc: return alu_add(a, b, alu_carry_);
  case kSbb: return alu_subtract(a, b, alu_carry_);
  case kAnd: return alu_logic(a & b);
  case kSub:
  case kCmp: return alu_subtract(a, b, false);
  case kXor: return alu_logic(a ^ b);
  case kRol: return shifted((a << 1) | (top ? 1U : 0U), top);
  case kRor: return shifted(shifted_right(a, low), low);
  case kRcl: return alu_rotate_left_carry(a);
  case kRcr: return alu_rotate_right_carry(a);
  case kShl: {
    const std::uint32_t result = a << 1;
    set_result_flags(result);
    alu_auxiliary_ = (a & 0x08) != 0;
    return shifted(result, top);
  }
  case kShr:
  case kSar: {
    const std::uint32_t result = shifted_right(a, operation == kSar && top);
    set_result_flags(result);
    alu_auxiliary_ = false;
    return shifted(result, low);
  }
  case kSetmo: return alu_logic(0xFFFF); // undocumented: all ones ("SETMO")
  case kDaa: {
    const std::uint32_t al = a & 0xFF;
    const bool low_digit = (al & 0x0F) > 9;
    alu_carry_ = alu_carry_ || (al >> 4) > 9 || ((al >> 4) == 9 && low_digit && !alu_auxiliary_);
    alu_auxiliary_ = alu_auxiliary_ || low_digit;
    const std::uint32_t result = (al + (alu_auxiliary_ ? 0x06U : 0U) + (alu_carry_ ? 0x60U : 0U)) & 0xFF;
    alu_overflow_ = (~al & result & 0x80) != 0;
    set_result_flags(result);
    return static_cast<std::uint16_t>(result);
  }
  case kDas: {
    const std::uint32_t al = a & 0xFF;
    alu_carry_ = alu_carry_ || al > (alu_auxiliary_ ? 0x9FU : 0x99U);
    alu_auxiliary_ = alu_auxiliary_ || (al & 0x0F) > 9;
    const std::uint32_t result = (al - (alu_auxiliary_ ? 0x06U : 0U) - (alu_carry_ ? 0x60U : 0U)) & 0xFF;
    alu_overflow_ = (al & ~result & 0x80) != 0;
    set_result_flags(result);
    return static_cast<std::uint16_t>(result);
  }
  case kAaa:
  case kAas: {
    alu_carry_ = alu_auxiliary_ || (a & 0x0F) > 9;
    alu_auxiliary_ = alu_carry_;
    const std::uint32_t adjust = alu_carry_ ? 6U : 0U;
    const std::uint32_t result = operation == kAaa ? a + adjust : a - adjust;
    alu_overflow_ = ((operation == kAaa ? ~a & result : a & ~result) & 0x80) != 0;
    set_result_flags(result);
    return static_cast<std::uint16_t>(result & 0x0F);
  }
  case kInc: return alu_increment(a);
  case kDec: return alu_decrement(a);
  case kNot: return alu_not(a);
  default: return alu_subtract(0, a, false); // NEG
  }
}

// ---- Operands ------------------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::write_rm(std::uint16_t value) {
  if (memory_) {
    operand_ = value;
  } else {
    write_register(modrm_rm(), value);
  }
}

// A result for the ModR/M operand. In memory it takes another line for the write (`W,RNI DD,P0`).
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::store_rm(std::uint16_t value, bool compare) {
  if (compare) {
    return;
  }
  write_rm(value);
  write_operand();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::write_operand() {
  if (memory_) {
    next_clock();
    write(Space::kData, Adjust::kKeep);
  }
}

// 1D4-1E3: the operand's address into IND, then the operand itself into OPR and tmpb.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::effective_address() {
  const int mode = modrm_ >> 6;
  const int rm = modrm_rm();
  const bool direct = mode == 0 && rm == 6;
  address_segment_ = (rm == 2 || rm == 3 || (rm == 6 && !direct)) ? kSs : kDs;
  if (direct) {
    tmpa_ = queue_read(); // 1DC
    next_clock();
    tmpa_ = static_cast<std::uint16_t>(tmpa_ | (queue_read() << 8)); // 1DD
    take_jump();
  } else {
    if (rm < 4) {
      const bool with_si = (rm & 1) == 0;
      const bool long_way = rm == 1 || rm == 2;
      tmpa_ = regs[rm < 2 ? kBx : kBp];
      if (long_way) {
        take_jump(); // [BX+DI] and [BP+SI] share the other forms' lines
      }
      next_clock();
      tmpb_ = regs[with_si ? kSi : kDi];
      next_clock();
      tmpa_ = static_cast<std::uint16_t>(tmpa_ + tmpb_);
      take_jump();
    } else {
      constexpr std::array<std::uint8_t, 4> kSingle = {kSi, kDi, kBp, kBx};
      tmpa_ = regs[kSingle[static_cast<std::size_t>(rm - 4)]]; // 003, 01F, 023, 037
      take_jump();
    }
    if (mode != 0) {
      next_clock();
      tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 1DE
      next_clock();
      if (mode == 1) {
        take_jump();
      } else {
        tmpb_ = static_cast<std::uint16_t>((tmpb_ & 0xFF) | (queue_read() << 8)); // 1DF
        next_clock();
      }
      tmpa_ = static_cast<std::uint16_t>(tmpa_ + tmpb_); // 1E0
      take_jump();
    }
  }
  next_clock();
  indirect_ = tmpa_;
  const bool no_read = opcode_ == 0x88 || opcode_ == 0x89 || opcode_ == 0x8C || opcode_ == 0x8D || opcode_ == 0x8F ||
                       opcode_ == 0xC6 || opcode_ == 0xC7;
  if (!no_read) {
    read(Space::kData, Adjust::kKeep); // 1E1
    next_clock();
    tmpb_ = operand_; // 1E2
  }
  return_from_routine();
}

// RTN: the ALU's carry is copied to F on the way.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::return_from_routine() {
  const std::uint16_t value = flags();
  eu_flags_ = static_cast<std::uint16_t>((value & ~x86::kCarry) | (alu_carry_ ? x86::kCarry : 0U));
  eu_flags_pending_ = true;
  take_jump();
  next_clock();
}

// 00C, 014, 018, 01C, 098, 09C: an immediate operand into tmpb, a byte sign-extended.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::load_immediate() {
  tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read()));
  next_clock();
  if (!word_ || opcode_ == 0x83) {
    take_jump();
  } else {
    tmpb_ = static_cast<std::uint16_t>((tmpb_ & 0xFF) | (queue_read() << 8));
    next_clock();
  }
}

// ---- Arithmetic ----------------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::arithmetic_rm_reg() {
  const auto operation = static_cast<std::uint8_t>((opcode_ >> 3) & 7);
  const bool compare = operation == kCmp;
  tmpa_ = rm_is_destination_ ? read_rm() : read_reg(); // 008
  load_alu_flags();
  next_clock();
  tmpb_ = rm_is_destination_ ? read_reg() : read_rm(); // 009
  if (compare) {
    next_last();
  } else {
    next_last_unless_memory();
  }
  const std::uint16_t result = alu(operation, tmpa_, tmpb_); // 00A
  commit_alu_flags();
  if (compare) {
    return;
  }
  if (rm_is_destination_) {
    store_rm(result);
  } else {
    write_reg(result);
  }
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::arithmetic_rm_immediate() {
  load_immediate(); // 00C
  const auto operation = static_cast<std::uint8_t>(modrm_reg());
  tmpa_ = read_rm(); // 00E
  load_alu_flags();
  next_last_unless_memory();
  const std::uint16_t result = alu(operation, tmpa_, tmpb_); // 00F
  commit_alu_flags();
  store_rm(result, operation == kCmp);
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::arithmetic_accumulator() {
  load_immediate(); // 018
  const auto operation = static_cast<std::uint8_t>((opcode_ >> 3) & 7);
  tmpa_ = accumulator(); // 01A
  load_alu_flags();
  next_last();
  const std::uint16_t result = alu(operation, tmpa_, tmpb_); // 01B
  commit_alu_flags();
  if (operation != kCmp) {
    set_accumulator(result);
  }
}

// 08C: the count is not masked: up to 255 turns of the loop.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::shift_by_cl() {
  const auto operation = static_cast<std::uint8_t>(kRol + modrm_reg());
  next_clock();
  tmpa_ = static_cast<std::uint16_t>(regs[kCx] & 0xFF); // 08D
  next_clock();
  tmpb_ = read_rm(); // 08E
  take_jump();
  next_clock();
  tmpa_ = alu_pass(tmpa_); // 090
  load_alu_flags();
  next_clock();
  while (alu_nonzero_) { // 091
    take_jump();
    next_clock();
    tmpb_ = alu(operation, tmpb_, 0); // 08F
    commit_alu_flags();
    next_clock();
    tmpa_ = alu_decrement(tmpa_); // 090
    load_alu_flags();
    next_clock();
  }
  next_clock();
  store_rm(tmpb_); // 092
}

// ---- Multiplication and division -----------------------------------------------------------------------------------

// 17F (CORX): tmpc x tmpb into tmpa:tmpc, one bit a turn.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::multiply_loop() {
  tmpa_ = 0;
  next_clock();
  tmpc_ = alu_rotate_right_carry(tmpc_); // 180
  int counter = word_ ? 15 : 7;
  next_clock();
  for (;;) {
    if (alu_carry_) { // 181
      next_clock();
      next_clock();
      tmpa_ = alu_add(tmpa_, tmpb_, false); // 183
      commit_alu_flags();
    } else {
      take_jump();
    }
    next_clock();
    next_clock();
    tmpa_ = alu_rotate_right_carry(tmpa_); // 185
    next_clock();
    tmpc_ = alu_rotate_right_carry(tmpc_); // 186
    if (counter == 0) {
      break;
    }
    --counter;
    take_jump();
    next_clock();
  }
  next_clock();
  return_from_routine(); // 187
}

// 188 (CORD): tmpa:tmpc by tmpb; the quotient, complemented, into tmpc and the remainder into tmpa. False if it
// doesn't fit: the divide error has then been taken.
template <class Link, bool kWordBus>
bool I808x<Link, kWordBus>::divide_loop() {
  next_clock();
  alu_subtract(tmpa_, tmpb_, false); // 189
  commit_alu_flags();
  int counter = word_ ? 15 : 7;
  next_clock();
  if (!alu_carry_) { // 18A
    take_jump();
    next_clock();
    divide_error();
    return false;
  }
  next_clock();
  for (;;) {
    next_clock();                          // 18B
    tmpc_ = alu_rotate_left_carry(tmpc_);  // 18C
    next_clock();
    tmpa_ = alu_rotate_left_carry(tmpa_);  // 18D
    next_clock();
    if (alu_carry_) { // 18E
      take_jump();
      next_clock();
      alu_carry_ = false; // 195 (RCY)
      next_clock();
      tmpa_ = alu_subtract(tmpa_, tmpb_, false, true); // 196
      if (counter != 0) {
        --counter;
        take_jump();
        next_clock();
        continue;
      }
      next_clock();
      take_jump(); // 197
      next_clock();
      break;
    }
    next_clock();
    alu_subtract(tmpa_, tmpb_, false); // 18F
    commit_alu_flags();
    next_clock();
    if (!alu_carry_) { // 190
      take_jump();
      next_clock();
      tmpa_ = alu_subtract(tmpa_, tmpb_, false, true); // 196
      if (counter != 0) {
        --counter;
        take_jump();
        next_clock();
        continue;
      }
      next_clock();
      take_jump(); // 197
      next_clock();
      break;
    }
    next_clock();
    if (counter == 0) { // 191
      next_clock();
      break;
    }
    --counter;
    take_jump();
    next_clock();
  }
  next_clock();
  tmpc_ = alu_rotate_left_carry(tmpc_); // 193
  next_clock();
  alu_rotate_left_carry(tmpc_); // 194: only its carry is wanted, by POSTIDIV
  return_from_routine();
  return true;
}

// 1BB: tmpb made positive, F1 taking its sign.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::negate_divisor() {
  next_clock();
  alu_rotate_left_carry(tmpb_); // 1BC
  next_clock();
  if (alu_carry_) { // 1BD
    next_clock();
    tmpb_ = alu_subtract(0, tmpb_, false); // 1BE
    repeat_ = !repeat_;
  } else {
    take_jump();
    next_clock(); // 1BF
  }
  return_from_routine();
}

// 1B6 (NEGATE): tmpa:tmpc negated.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::negate_product() {
  next_clock();
  const std::uint16_t low = alu_subtract(0, tmpc_, false); // 1B7
  tmpc_ = low;
  commit_alu_flags();
  next_clock();
  if (alu_carry_) { // 1B8
    take_jump();
    next_clock();
    tmpa_ = alu_not(tmpa_); // 1BA
  } else {
    next_clock();
    next_clock();
    tmpa_ = alu_subtract(0, tmpa_, false); // 1BA
  }
  repeat_ = !repeat_;
  next_clock();
  negate_divisor();
}

// 1C0 (PREIMUL): both factors made positive.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::negate_multiplier() {
  alu_rotate_left_carry(tmpc_);
  next_clock();
  if (alu_carry_) { // 1C1
    next_clock();
    tmpc_ = alu_subtract(0, tmpc_, false); // 1C2
    repeat_ = !repeat_;
    next_clock();
  }
  take_jump(); // 1C1 or 1C3
  next_clock();
  negate_divisor();
}

// 1B4 (PREIDIV): the dividend and divisor made positive.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::negate_dividend() {
  alu_rotate_left_carry(tmpa_);
  next_clock();
  if (alu_carry_) { // 1B5
    next_clock();
    negate_product();
    return;
  }
  take_jump();
  next_clock();
  negate_divisor();
}

// 1C4 (POSTIDIV): the signs put back. The quotient is what the ALU shows afterwards. False after a divide error.
template <class Link, bool kWordBus>
bool I808x<Link, kWordBus>::fix_quotient_sign(std::uint16_t& quotient) {
  if (!alu_carry_) {
    take_jump();
    next_clock();
    divide_error();
    return false;
  }
  next_clock();
  next_clock();
  alu_rotate_left_carry(tmpb_); // 1C6: tmpb is the high half of the dividend: its sign is the remainder's
  next_clock();
  if (alu_carry_) { // 1C7
    next_clock();
    tmpa_ = alu_subtract(0, tmpa_, false); // 1C8
  } else {
    take_jump();
  }
  next_clock();
  next_clock(); // 1C9
  const bool negative = repeat_; // 1CA
  if (negative) {
    take_jump();
  } else {
    next_clock();
  }
  next_clock();
  // 1CC
  alu_carry_ = false;
  eu_flags_ = static_cast<std::uint16_t>(flags() & ~(x86::kCarry | x86::kOverflow));
  eu_flags_pending_ = true;
  return_from_routine();
  quotient = negative ? alu_increment(tmpc_) : alu_not(tmpc_);
  return true;
}

// 1CD (IMULCOF) and 1D2 (MULCOF): carry and overflow say whether the upper half of the product is needed.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::multiply_flags(bool is_signed) {
  next_clock();
  if (is_signed) {
    tmpb_ = 0;
    alu_rotate_left_carry(tmpc_); // 1CE
    next_clock();
    alu_add(tmpa_, tmpb_, alu_carry_); // 1CF
    commit_alu_flags();
  } else {
    alu_pass(tmpa_); // 1D3
    commit_alu_flags();
    take_jump();
  }
  next_clock();
  const bool fits = (flags() & x86::kZero) != 0; // 1D0
  if (fits) {
    take_jump();
  }
  next_clock();
  alu_carry_ = !fits; // 1CC or 1D1
  constexpr std::uint32_t kBoth = x86::kCarry | x86::kOverflow;
  eu_flags_ = static_cast<std::uint16_t>(fits ? flags() & ~kBoth : flags() | kBoth);
  eu_flags_pending_ = true;
  return_from_routine();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::multiply() {
  const bool is_signed = (modrm_ & 0x08) != 0;
  tmpc_ = word_ ? regs[kAx] : reg8(0); // 150, 158
  next_clock();
  tmpb_ = read_rm();
  // The microcode's LRCY tmpc is in the ALU here; PREIMUL reads its carry.
  if (is_signed) {
    take_jump();
    next_clock();
    negate_multiplier();
  } else {
    next_clock();
  }
  take_jump(); // 152
  next_clock();
  multiply_loop();
  if (repeat_) { // 153
    take_jump();
    next_clock();
    negate_product();
  } else {
    next_clock();
  }
  if (is_signed) { // 154
    take_jump();
    next_clock();
    multiply_flags(true);
  } else {
    next_clock();
  }
  if (word_) { // 155, 15D
    regs[kAx] = tmpc_;
  } else {
    set_reg8(0, static_cast<std::uint8_t>(tmpc_));
  }
  if (is_signed) {
    take_jump();
  } else {
    next_clock();
    take_jump(); // 156
    next_clock();
    multiply_flags(false);
    if (word_) {
      regs[kDx] = tmpa_;
    } else {
      set_reg8(4, static_cast<std::uint8_t>(tmpa_));
    }
    return;
  }
  next_clock();
  if (word_) { // 157, 15F
    regs[kDx] = tmpa_;
  } else {
    set_reg8(4, static_cast<std::uint8_t>(tmpa_));
  }
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::divide() {
  const bool is_signed = (modrm_ & 0x08) != 0;
  tmpa_ = word_ ? regs[kDx] : reg8(4); // 160, 168
  next_clock();
  tmpc_ = word_ ? regs[kAx] : reg8(0);
  next_clock();
  tmpb_ = read_rm();
  if (is_signed) {
    take_jump();
    next_clock();
    negate_dividend();
  } else {
    next_clock();
  }
  take_jump(); // 163
  next_clock();
  if (!divide_loop()) {
    return;
  }
  next_clock(); // 164
  tmpb_ = word_ ? regs[kDx] : reg8(4); // 165
  std::uint16_t quotient = 0;
  if (is_signed) {
    take_jump();
    next_clock();
    if (!fix_quotient_sign(quotient)) {
      return;
    }
  } else {
    next_clock();
    quotient = alu_not(tmpc_);
  }
  if (word_) { // 166, 16E
    regs[kAx] = quotient;
  } else {
    set_reg8(0, static_cast<std::uint8_t>(quotient));
  }
  next_last();
  if (word_) { // 167, 16F
    regs[kDx] = tmpa_;
  } else {
    set_reg8(4, static_cast<std::uint8_t>(tmpa_));
  }
}

// ---- The stack, calls and jumps ------------------------------------------------------------------------------------

// 024-033: `source` is a register's number, or one of these.
inline constexpr int kPushOperand = 8;
inline constexpr int kPushSegment = 9;
inline constexpr int kPushFlags = 10;

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::push_value(int source) {
  tmpa_ = regs[kSp];
  next_clock();
  indirect_ = static_cast<std::uint16_t>(tmpa_ - 2);
  next_clock();
  regs[kSp] = indirect_;
  next_clock();
  // The value is read after SP has moved: PUSH SP stores the new SP.
  switch (source) {
  case kPushOperand: operand_ = read_rm(); break;
  case kPushSegment: operand_ = segments[static_cast<std::size_t>((opcode_ >> 3) & 3)]; break;
  case kPushFlags: operand_ = flags(); break;
  default: operand_ = regs[static_cast<std::size_t>(source)]; break;
  }
  write(Space::kStack, Adjust::kKeep);
}

// 077 (NEARCALL): IP is pushed, and execution goes on at tmpb.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::near_call_tail(bool far_call) {
  fetch_ip_ = tmpb_;
  flush();
  next_clock();
  tmpc_ = indirect_; // 078
  next_clock();
  indirect_ = far_call ? tmpc_ : static_cast<std::uint16_t>(tmpc_ - 2); // 079
  next_clock();
  regs[kSp] = indirect_; // 07A
  write(Space::kStack, Adjust::kKeep);
}

// 06B (FARCALL): CS and IP are pushed, and execution goes on at tmpa:tmpb.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::far_call() {
  tmpc_ = regs[kSp];
  suspend();
  next_clock();
  far_call_from_correct();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::far_call_from_correct() {
  indirect_ = static_cast<std::uint16_t>(tmpc_ - 2); // 06C
  correct();
  next_clock();
  operand_ = segments[kCs]; // 06D
  write(Space::kStack, Adjust::kMinusTwo);
  next_clock();
  segments[kCs] = tmpa_; // 06E
  next_clock();
  operand_ = fetch_ip_; // 06F
  take_jump();
  next_clock();
  near_call_tail(true);
}

// 0D2 (RELJMP)
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::relative_jump() {
  take_jump();
  next_clock();
  suspend();
  next_clock();
  correct(); // 0D3
  next_clock();
  tmpa_ = fetch_ip_; // 0D4
  next_clock();
  fetch_ip_ = static_cast<std::uint16_t>(tmpa_ + tmpb_); // 0D5
  flush();
}

// 0C2 (FARRET): IP, and for a far return CS, from the stack.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::far_return() {
  take_jump();
  next_clock();
  indirect_ = regs[kSp];
  read(Space::kStack, Adjust::kPlusTwo);
  next_clock();
  suspend(); // 0C3
  next_clock();
  fetch_ip_ = operand_; // 0C4
  if ((opcode_ & 0x08) != 0) {
    take_jump();
    next_clock();
    read(Space::kStack, Adjust::kPlusTwo); // 0C6
    next_clock();
    segments[kCs] = operand_; // 0C7
  } else {
    next_clock(); // 0C5
  }
  flush();
  return_from_routine();
}

// ---- Interrupts ----------------------------------------------------------------------------------------------------

// 1E4: what RESET runs before the first fetch.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::run_reset() {
  entry_ = Entry::kNone;
  opcode_ = 0;
  segments[kDs] = 0;
  suspend();
  next_clock();
  segments[kCs] = 0xFFFF;
  next_clock();
  fetch_ip_ = 0;
  flush();
  next_clock();
  set_flags(0);
  next_clock();
  segments[kEs] = 0;
  next_clock();
  segments[kSs] = 0;
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::run_interrupt() {
  const Entry entry = entry_;
  entry_ = Entry::kNone;
  boundary_checked_ = false;
  overridden_ = false;
  repeat_ = false;
  repeat_not_equal_ = false;
  if (lock_) {
    lock_ = false;
    if constexpr (requires { link_.lock(false); }) {
      link_.lock(false);
    }
  }
  opcode_ = 0;
  modrm_ = 0;
  word_ = true;
  memory_ = false;
  port_ = false;
  address_segment_ = kDs;
  rm_is_destination_ = true;
  halt_starting_ = false;
  load_alu_flags();
  next_clock();

  if (entry == Entry::kTrap || entry == Entry::kNmi) {
    interrupt_from_vector(entry == Entry::kTrap ? 1 : 2); // 198, 199
    return;
  }
  if constexpr (kWordBus) {
    indirect_ = 0; // 19A
    acknowledge_interrupt();
    next_clock();
    suspend(); // 19B
    next_clock();
    acknowledge_interrupt(); // 19C
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(operand_ & 0xFF); // 19D
    suspend();
  } else {
    // The 8088's one request makes both acknowledge cycles, and the vector is in the second one's byte.
    tmpc_ = regs[kAx]; // 19A
    acknowledge_interrupt();
    next_clock();
    regs[kAx] = operand_; // 19B
    suspend();
    next_clock();
    tmpb_ = reg8(4); // 19C
    next_clock();
    regs[kAx] = tmpc_; // 19D
  }
  next_clock();
  interrupt_service();
}

// A vector the microcode supplies itself (traps, NMI, INT 3, INTO, divide errors), or INT n's.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::interrupt_from_vector(std::uint8_t vector) {
  word_ = true;
  port_ = false;
  tmpb_ = vector;
  take_jump();
  next_clock();
  if constexpr (kWordBus) {
    suspend(); // 19D
    next_clock();
  }
  interrupt_service();
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::divide_error() {
  interrupt_from_vector(0); // 1A7
}

// 19E (INTR): the handler's address from the table, then FLAGS, CS and IP on the stack.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::interrupt_service() {
  tmpb_ = static_cast<std::uint16_t>(tmpb_ & 0xFF);
  next_clock();
  tmpb_ = static_cast<std::uint16_t>(tmpb_ * 2); // 19F
  next_clock();
  indirect_ = static_cast<std::uint16_t>(tmpb_ * 2); // 1A0
  read(Space::kNone, Adjust::kPlusTwo);
  next_clock();
  tmpb_ = operand_; // 1A1
  next_clock();
  tmpc_ = regs[kSp]; // 1A2
  read(Space::kNone, Adjust::kKeep);
  next_clock();
  tmpa_ = operand_; // 1A3
  if constexpr (!kWordBus) {
    suspend();
  }
  next_clock();
  operand_ = flags(); // 1A4 (CITF)
  eu_flags_ = static_cast<std::uint16_t>(operand_ & ~(x86::kInterrupt | x86::kTrap));
  eu_flags_pending_ = true;
  next_clock();
  indirect_ = static_cast<std::uint16_t>(tmpc_ - 2); // 1A5
  write(Space::kStack, Adjust::kKeep);
  next_clock();
  tmpc_ = indirect_; // 1A6
  take_jump();
  next_clock();
  far_call_from_correct();
}

// ---- String instructions -------------------------------------------------------------------------------------------

// 112 (RPTS): nothing to do if CX is 0. True if the instruction is over.
template <class Link, bool kWordBus>
bool I808x<Link, kWordBus>::repeat_start() {
  if (!repeat_) {
    next_clock();
    return false;
  }
  take_jump();
  next_clock();
  tmpc_ = regs[kCx];
  next_clock();
  alu_pass(tmpc_); // 113
  next_clock();
  if (!alu_nonzero_) { // 114
    next_clock(); // 115
    return true;
  }
  take_jump();
  next_clock();
  return_from_routine(); // 116
  return false;
}

// 118 (RPTI): an interrupt is waiting, so the instruction backs up over itself and one prefix, whatever it had.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::repeat_interrupted() {
  take_jump();
  next_clock();
  regs[kCx] = tmpc_;
  suspend();
  next_clock();
  correct(); // 119
  next_clock();
  tmpb_ = fetch_ip_; // 11A
  next_clock();
  fetch_ip_ = static_cast<std::uint16_t>(tmpb_ - 2); // 11B
  flush();
}

// MOVS and LODS. `resumed`: this step carries on with the next iteration.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::string_move(bool resumed) {
  if (!resumed && repeat_start()) { // 12C
    return;
  }
  repeat_loop_ = Repeat::kNo;
  indirect_ = regs[kSi]; // 12D
  read(Space::kData, Adjust::kStringStep);
  next_clock();
  regs[kSi] = indirect_; // 12E
  if ((opcode_ & 0x08) != 0) {
    take_jump();
    next_clock();
    set_accumulator(operand_); // 1F8
    if (!repeat_) {
      next_clock(); // 1F9
      return;
    }
    take_jump();
  } else {
    next_clock();
    indirect_ = regs[kDi]; // 12F
    write(Space::kExtra, Adjust::kStringStep);
    next_clock();
    regs[kDi] = indirect_; // 130
    if (!repeat_) {
      take_jump();
      next_clock(); // 133
      return;
    }
  }
  next_clock();
  tmpc_ = alu_decrement(tmpc_); // 131
  if (interrupt_waiting_) {
    repeat_interrupted();
    return;
  }
  next_clock();
  regs[kCx] = tmpc_; // 132
  if (!alu_nonzero_) {
    next_clock(); // 133
    return;
  }
  take_jump();
  next_clock();
  repeat_loop_ = Repeat::kMove;
}

// CMPS and SCAS.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::string_compare(bool resumed) {
  if (!resumed && repeat_start()) { // 120
    return;
  }
  repeat_loop_ = Repeat::kNo;
  tmpa_ = accumulator(); // 121
  if ((opcode_ & 0x08) != 0) {
    take_jump();
  } else {
    next_clock();
    indirect_ = regs[kSi]; // 122
    read(Space::kData, Adjust::kStringStep);
    next_clock();
    regs[kSi] = indirect_; // 123
    next_clock();
    tmpa_ = operand_; // 124
  }
  next_clock();
  indirect_ = regs[kDi]; // 125
  read(Space::kExtra, Adjust::kStringStep);
  next_clock();
  tmpb_ = operand_; // 126
  next_clock();
  alu_subtract(tmpa_, tmpb_, false); // 127
  commit_alu_flags();
  next_clock();
  regs[kDi] = indirect_; // 128
  if (!repeat_) {
    take_jump();
    next_clock(); // 1F4
    return;
  }
  next_clock();
  regs[kCx] = alu_decrement(tmpc_); // 129
  if (((flags_ & x86::kZero) != 0) == repeat_not_equal_) {
    take_jump();
    next_clock();
    return;
  }
  next_clock();
  tmpc_ = regs[kCx]; // 12A
  if (interrupt_waiting_) {
    repeat_interrupted();
    return;
  }
  next_clock();
  if (!alu_nonzero_) { // 12B
    next_clock();
    return;
  }
  take_jump();
  next_clock();
  repeat_loop_ = Repeat::kCompare;
}

// STOS.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::string_store(bool resumed) {
  if (!resumed) {
    indirect_ = regs[kDi]; // 11C
    if (repeat_start()) {
      return;
    }
  }
  repeat_loop_ = Repeat::kNo;
  operand_ = accumulator(); // 11D
  write(Space::kExtra, Adjust::kStringStep);
  next_clock();
  regs[kDi] = indirect_; // 11E
  if (!repeat_) {
    take_jump();
    next_clock(); // 1F1
    return;
  }
  next_clock();
  tmpc_ = alu_decrement(tmpc_); // 11F
  if (interrupt_waiting_) {
    repeat_interrupted();
    return;
  }
  next_clock();
  regs[kCx] = tmpc_; // 1F0
  if (!alu_nonzero_) {
    next_clock(); // 1F1
    return;
  }
  take_jump();
  next_clock();
  repeat_loop_ = Repeat::kStore;
}

// 0F8 (WAIT): until TEST# is low, or an interrupt comes, which returns to the WAIT itself.
template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::wait_for_test() {
  repeat_loop_ = Repeat::kNo;
  if (busy_line_) {
    take_jump();
    next_clock();
    if (interrupt_waiting_) { // 0FB
      take_jump();
      next_clock();
      suspend(); // 0FD
      next_clock();
      correct(); // 0FE
      next_clock();
      tmpc_ = fetch_ip_; // 0FF
      next_clock();
      fetch_ip_ = static_cast<std::uint16_t>(tmpc_ - 1); // 1EC
      flush();
      return;
    }
    next_clock();
    take_jump(); // 0FC
    next_clock();
    repeat_loop_ = Repeat::kWait;
    return;
  }
  next_clock();
  next_clock(); // 0FA
}

// ---- The instructions ----------------------------------------------------------------------------------------------

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::execute_shift_group() {
  const auto operation = static_cast<std::uint8_t>(kRol + modrm_reg());
  if ((opcode_ & 0x02) != 0) {
    shift_by_cl();
    return;
  }
  tmpb_ = read_rm(); // 088
  load_alu_flags();
  next_last_unless_memory();
  const std::uint16_t result = alu(operation, tmpb_, 0); // 089
  commit_alu_flags();
  store_rm(result);
}

template <class Link, bool kWordBus>
void I808x<Link, kWordBus>::execute() {
  const auto jump_condition = [this] {
    const std::uint32_t value = flags();
    const bool less = ((value & x86::kSign) != 0) != ((value & x86::kOverflow) != 0);
    switch ((opcode_ >> 1) & 7) {
    case 0: return (value & x86::kOverflow) != 0;
    case 1: return (value & x86::kCarry) != 0;
    case 2: return (value & x86::kZero) != 0;
    case 3: return (value & (x86::kCarry | x86::kZero)) != 0;
    case 4: return (value & x86::kSign) != 0;
    case 5: return (value & x86::kParity) != 0;
    case 6: return less;
    default: return less || (value & x86::kZero) != 0;
    }
  };
  const auto load_flags = [this](std::uint16_t value) {
    eu_flags_ = static_cast<std::uint16_t>((value & 0x0FD5) | 0xF002);
    eu_flags_pending_ = true;
  };

  switch (opcode_) {
  case 0x06: case 0x0E: case 0x16: case 0x1E: // PUSH segment
    push_value(kPushSegment);
    return;

  case 0x07: case 0x0F: case 0x17: case 0x1F: // POP segment (0F: POP CS, which leaves the queue alone)
    indirect_ = regs[kSp]; // 038
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    regs[kSp] = indirect_;
    next_last();
    segments[static_cast<std::size_t>((opcode_ >> 3) & 3)] = operand_;
    return;

  case 0x27: case 0x2F: // DAA, DAS
    tmpa_ = reg8(0); // 144
    load_alu_flags();
    next_clock();
    next_clock();
    set_reg8(0, static_cast<std::uint8_t>(alu(opcode_ == 0x27 ? kDaa : kDas, tmpa_, 0))); // 146
    commit_alu_flags();
    next_last();
    return;

  case 0x37: case 0x3F: { // AAA, AAS
    const bool subtracts = opcode_ == 0x3F;
    tmpa_ = reg8(0); // 148
    load_alu_flags();
    next_clock();
    next_clock();
    set_reg8(0, static_cast<std::uint8_t>(alu(subtracts ? kAas : kAaa, tmpa_, 0))); // 14A
    commit_alu_flags();
    next_clock();
    if (subtracts) { // 14B
      take_jump();
    } else {
      next_clock(); // 14C
    }
    next_clock();
    if (alu_carry_) { // 14D
      next_clock();
      set_reg8(4, static_cast<std::uint8_t>(reg8(4) + (subtracts ? -1 : 1))); // 14E
    } else {
      take_jump();
      next_clock();
    }
    return;
  }

  case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: // INC register
  case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: { // DEC register
    std::uint16_t& target = regs[static_cast<std::size_t>(opcode_ & 7)];
    tmpb_ = target; // 17C
    load_alu_flags();
    next_last();
    target = (opcode_ & 0x08) != 0 ? alu_decrement(tmpb_) : alu_increment(tmpb_);
    commit_alu_flags();
    return;
  }

  case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57: // PUSH register
    push_value(opcode_ & 7);
    return;

  case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: // POP register
    indirect_ = regs[kSp]; // 034
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    regs[kSp] = indirect_;
    next_last();
    regs[static_cast<std::size_t>(opcode_ & 7)] = operand_;
    return;

  case 0x60: case 0x61: case 0x62: case 0x63: case 0x64: case 0x65: case 0x66: case 0x67: // aliases of 70-7F
  case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F:
  case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77: // Jcc
  case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F:
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 0E8
    next_clock();
    if (jump_condition() != ((opcode_ & 1) != 0)) { // 0E9
      relative_jump();
    } else {
      next_clock(); // 0EA
    }
    return;

  case 0x80: case 0x81: case 0x82: case 0x83: // arithmetic r/m, immediate
    arithmetic_rm_immediate();
    return;

  case 0x84: case 0x85: // TEST r/m, register
    tmpa_ = read_rm(); // 094
    next_clock();
    tmpb_ = read_reg();
    next_last();
    alu_logic(static_cast<std::uint32_t>(tmpa_ & tmpb_));
    commit_alu_flags();
    return;

  case 0x86: case 0x87: // XCHG r/m, register
    tmpa_ = read_reg(); // 0A4
    next_clock();
    tmpb_ = read_rm();
    next_clock();
    write_reg(tmpb_);
    next_last_unless_memory();
    store_rm(tmpa_); // 0A7
    return;

  case 0x88: case 0x89: // MOV r/m, register
    tmpb_ = read_reg(); // 000
    next_last_unless_memory();
    store_rm(tmpb_);
    return;

  case 0x8A: case 0x8B: // MOV register, r/m
    tmpb_ = read_rm();
    next_last();
    write_reg(tmpb_);
    return;

  case 0x8C: // MOV r/m, segment
    store_rm(read_reg()); // 0EC
    return;

  case 0x8D: // LEA (of a register: whatever address was used last)
    regs[static_cast<std::size_t>(modrm_reg())] = indirect_; // 004
    return;

  case 0x8E: // MOV segment, r/m (CS too)
    write_reg(read_rm()); // 0EC
    return;

  case 0x8F: // POP r/m
    tmpa_ = indirect_; // 040
    next_clock();
    indirect_ = regs[kSp];
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    regs[kSp] = indirect_; // 042
    next_clock();
    indirect_ = tmpa_;
    next_last_unless_memory();
    store_rm(operand_); // 044
    return;

  case 0x90: case 0x91: case 0x92: case 0x93: case 0x94: case 0x95: case 0x96: case 0x97: { // XCHG AX, register
    std::uint16_t& target = regs[static_cast<std::size_t>(opcode_ & 7)];
    tmpb_ = target; // 084
    next_clock();
    target = regs[kAx];
    next_last();
    regs[kAx] = tmpb_;
    return;
  }

  case 0x98: // CBW
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(reg8(0))); // 054
    next_last();
    regs[kAx] = tmpb_;
    return;

  case 0x99: { // CWD
    const bool negative = (regs[kAx] & 0x8000) != 0;
    next_clock(); // 058
    next_clock();
    if (negative) { // 05A
      take_jump();
    }
    next_clock();
    regs[kDx] = negative ? 0xFFFF : 0; // 05B, 05D
    next_last();
    return;
  }

  case 0x9A: // CALL far immediate
    tmpb_ = queue_read(); // 070
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    tmpa_ = queue_read();
    next_clock();
    tmpa_ = static_cast<std::uint16_t>(tmpa_ | (queue_read() << 8)); // 073
    take_jump();
    next_clock();
    far_call();
    return;

  case 0x9B: // WAIT
    wait_for_test();
    return;

  case 0x9C: // PUSHF
    push_value(kPushFlags);
    return;

  case 0x9D: // POPF
    indirect_ = regs[kSp]; // 03C
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    regs[kSp] = indirect_;
    next_last();
    load_flags(operand_);
    return;

  case 0x9E: // SAHF
    next_clock(); // 100
    next_clock();
    tmpa_ = static_cast<std::uint16_t>((flags() & 0xFF00) | reg8(4)); // 101, 102
    next_last();
    load_flags(tmpa_);
    return;

  case 0x9F: // LAHF
    next_last(); // 104
    set_reg8(4, static_cast<std::uint8_t>(flags()));
    return;

  case 0xA0: case 0xA1: // MOV accumulator, [address]
    tmpb_ = queue_read(); // 060
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    indirect_ = tmpb_;
    read(Space::kData, Adjust::kKeep);
    next_clock();
    set_accumulator(operand_); // 063
    return;

  case 0xA2: case 0xA3: // MOV [address], accumulator
    tmpb_ = queue_read(); // 064
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    indirect_ = tmpb_;
    next_clock();
    operand_ = accumulator(); // 067
    write(Space::kData, Adjust::kKeep);
    return;

  case 0xA4: case 0xA5: // MOVS
  case 0xAC: case 0xAD: // LODS
    string_move(false);
    return;

  case 0xA6: case 0xA7: // CMPS
  case 0xAE: case 0xAF: // SCAS
    string_compare(false);
    return;

  case 0xA8: case 0xA9: // TEST accumulator, immediate
    load_immediate(); // 09C
    tmpa_ = accumulator();
    next_last();
    alu_logic(static_cast<std::uint32_t>(tmpa_ & tmpb_));
    commit_alu_flags();
    return;

  case 0xAA: case 0xAB: // STOS
    string_store(false);
    return;

  case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6: case 0xB7: // MOV register, immediate
  case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF:
    load_immediate(); // 01C
    write_register(opcode_ & 7, tmpb_);
    return;

  case 0xC0: case 0xC2: // RET immediate (C0 is an alias)
  case 0xC8: case 0xCA: // RETF immediate (C8 is an alias)
    tmpa_ = queue_read(); // 0CC
    next_clock();
    tmpa_ = static_cast<std::uint16_t>(tmpa_ | (queue_read() << 8));
    far_return();
    tmpb_ = indirect_; // 0CE
    next_clock();
    regs[kSp] = static_cast<std::uint16_t>(tmpa_ + tmpb_);
    return;

  case 0xC1: case 0xC3: // RET (C1 is an alias)
    indirect_ = regs[kSp]; // 0BC
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    suspend();
    next_clock();
    fetch_ip_ = operand_; // 0BE
    flush();
    next_clock();
    regs[kSp] = indirect_;
    return;

  case 0xC4: case 0xC5: // LES, LDS
    regs[static_cast<std::size_t>(modrm_reg())] = operand_; // 0F0, 0F4
    next_clock();
    tmpc_ = indirect_;
    next_clock();
    indirect_ = static_cast<std::uint16_t>(tmpc_ + 2);
    read(Space::kData, Adjust::kKeep);
    next_clock();
    segments[opcode_ == 0xC4 ? kEs : kDs] = operand_;
    return;

  case 0xC6: case 0xC7: // MOV r/m, immediate
    load_immediate(); // 014
    store_rm(tmpb_);
    return;

  case 0xC9: case 0xCB: // RETF (C9 is an alias)
    far_return(); // 0C0
    regs[kSp] = indirect_;
    return;

  case 0xCC: // INT 3
    take_jump(); // 1B0
    next_clock();
    interrupt_from_vector(3);
    return;

  case 0xCD: { // INT n
    const std::uint8_t vector = queue_read(); // 1A8
    if constexpr (kWordBus) {
      next_clock();
    }
    interrupt_from_vector(vector);
    return;
  }

  case 0xCE: // INTO
    next_clock(); // 1AC
    if ((flags() & x86::kOverflow) != 0) {
      take_jump();
      next_clock();
      interrupt_from_vector(4);
    } else {
      next_clock(); // 1AE
    }
    return;

  case 0xCF: // IRET
    far_return(); // 0C8
    read(Space::kStack, Adjust::kPlusTwo);
    next_clock();
    load_flags(operand_); // 0CA
    next_clock();
    regs[kSp] = indirect_;
    return;

  case 0xD0: case 0xD1: case 0xD2: case 0xD3: // shifts and rotates
    execute_shift_group();
    return;

  case 0xD4: // AAM (any base)
    tmpb_ = queue_read(); // 174
    next_clock();
    tmpa_ = 0;
    next_clock();
    tmpc_ = reg8(0);
    take_jump(); // 176
    next_clock();
    if (!divide_loop()) {
      return;
    }
    next_clock(); // 177
    set_reg8(4, static_cast<std::uint8_t>(alu_not(tmpc_))); // 178
    next_last();
    set_reg8(0, static_cast<std::uint8_t>(alu_pass(tmpa_))); // 179
    commit_alu_flags();
    return;

  case 0xD5: // AAD (any base)
    tmpc_ = queue_read(); // 170
    next_clock();
    tmpb_ = reg8(4);
    take_jump(); // 171
    next_clock();
    multiply_loop();
    tmpb_ = reg8(0); // 172
    next_clock();
    set_reg8(4, 0); // 173
    take_jump();
    next_clock();
    set_reg8(0, static_cast<std::uint8_t>(alu_add(tmpc_, tmpb_, false))); // 179
    commit_alu_flags();
    return;

  case 0xD6: // SALC (undocumented): AL all carries
    if (alu_carry_) { // 0A0
      take_jump();
    }
    next_clock();
    set_reg8(0, alu_carry_ ? 0xFF : 0x00);
    return;

  case 0xD7: // XLAT
    next_clock(); // 10C
    tmpa_ = reg8(0);
    next_clock();
    tmpb_ = regs[kBx];
    next_clock();
    indirect_ = static_cast<std::uint16_t>(tmpa_ + tmpb_); // 10F
    read(Space::kData, Adjust::kKeep);
    next_clock();
    set_reg8(0, static_cast<std::uint8_t>(operand_));
    return;

  case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF: // ESC
    if constexpr (requires { link_.escape(std::uint8_t{}, std::uint8_t{}, std::uint32_t{}); }) {
      const Segment segment = overridden_ ? override_ : address_segment_;
      const std::uint32_t address = ((static_cast<std::uint32_t>(segments[segment]) << 4) + indirect_) & 0xFFFFF;
      link_.escape(opcode_, modrm_, memory_ ? address : 0);
    }
    return; // 108

  case 0xE0: case 0xE1: // LOOPNE, LOOPE
    tmpc_ = regs[kCx]; // 138
    next_clock();
    regs[kCx] = alu_decrement(tmpc_);
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 13A
    if (((flags() & x86::kZero) != 0) != ((opcode_ & 1) != 0)) {
      take_jump();
      next_clock();
      return;
    }
    next_clock();
    if (alu_nonzero_) { // 13B
      relative_jump();
    } else {
      next_clock();
    }
    return;

  case 0xE2: // LOOP
    tmpc_ = regs[kCx]; // 140
    next_clock();
    regs[kCx] = alu_decrement(tmpc_);
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 142
    if (alu_nonzero_) {
      relative_jump();
    } else {
      next_clock();
    }
    return;

  case 0xE3: // JCXZ
    tmpc_ = regs[kCx]; // 134
    next_clock();
    alu_pass(tmpc_);
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 136
    if (alu_nonzero_) {
      take_jump();
      next_clock();
    } else {
      next_clock();
      relative_jump(); // 137
    }
    return;

  case 0xE4: case 0xE5: // IN accumulator, port
    tmpb_ = queue_read(); // 0AC
    next_clock();
    next_clock();
    indirect_ = tmpb_; // 0AE
    read(Space::kNone, Adjust::kKeep);
    next_clock();
    set_accumulator(operand_);
    return;

  case 0xE6: case 0xE7: // OUT port, accumulator
    tmpb_ = queue_read(); // 0B0
    next_clock();
    next_clock();
    indirect_ = tmpb_; // 0B2
    next_clock();
    operand_ = regs[kAx];
    write(Space::kNone, Adjust::kKeep);
    return;

  case 0xE8: // CALL near
    tmpb_ = queue_read(); // 07C
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    tmpc_ = regs[kSp]; // 07E
    suspend();
    next_clock();
    indirect_ = static_cast<std::uint16_t>(tmpc_ - 2);
    correct();
    next_clock();
    tmpa_ = fetch_ip_; // 080
    next_clock();
    fetch_ip_ = static_cast<std::uint16_t>(tmpa_ + tmpb_);
    flush();
    next_clock();
    regs[kSp] = indirect_; // 082
    take_jump();
    next_clock();
    operand_ = tmpa_;
    write(Space::kStack, Adjust::kKeep);
    return;

  case 0xE9: // JMP near
    tmpb_ = queue_read(); // 0D0
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    suspend();
    next_clock();
    correct();
    next_clock();
    tmpa_ = fetch_ip_;
    next_clock();
    fetch_ip_ = static_cast<std::uint16_t>(tmpa_ + tmpb_);
    flush();
    return;

  case 0xEA: // JMP far immediate
    tmpb_ = queue_read(); // 0E0
    next_clock();
    tmpb_ = static_cast<std::uint16_t>(tmpb_ | (queue_read() << 8));
    next_clock();
    tmpa_ = queue_read();
    next_clock();
    tmpa_ = static_cast<std::uint16_t>(tmpa_ | (queue_read() << 8));
    next_clock();
    suspend(); // 0E4
    next_clock();
    fetch_ip_ = tmpb_;
    next_clock();
    segments[kCs] = tmpa_;
    flush();
    return;

  case 0xEB: // JMP short
    tmpb_ = static_cast<std::uint16_t>(static_cast<std::int8_t>(queue_read())); // 0D0
    relative_jump();
    return;

  case 0xEC: case 0xED: // IN accumulator, DX
    indirect_ = regs[kDx]; // 0B4
    read(Space::kNone, Adjust::kKeep);
    next_clock();
    set_accumulator(operand_);
    return;

  case 0xEE: case 0xEF: // OUT DX, accumulator
    indirect_ = regs[kDx]; // 0B8
    next_clock();
    operand_ = regs[kAx];
    write(Space::kNone, Adjust::kKeep);
    return;

  case 0xF6: case 0xF7:
    switch (modrm_reg()) {
    case 0: case 1: // TEST r/m, immediate
      load_immediate(); // 098
      tmpa_ = read_rm();
      next_last_unless_memory();
      alu_logic(static_cast<std::uint32_t>(tmpa_ & tmpb_));
      commit_alu_flags();
      return;
    case 2: // NOT
      tmpb_ = read_rm(); // 04C
      next_last_unless_memory();
      store_rm(static_cast<std::uint16_t>(~tmpb_));
      return;
    case 3: { // NEG
      tmpb_ = read_rm(); // 050
      next_last_unless_memory();
      const std::uint16_t result = alu_subtract(0, tmpb_, false);
      commit_alu_flags();
      store_rm(result);
      return;
    }
    case 4: case 5: // MUL, IMUL
      multiply();
      return;
    default: // DIV, IDIV
      divide();
      return;
    }

  case 0xFE: case 0xFF:
    switch (modrm_reg()) {
    case 0: case 1: { // INC, DEC
      tmpb_ = read_rm(); // 020
      load_alu_flags();
      next_last_unless_memory();
      const std::uint16_t result = modrm_reg() == 0 ? alu_increment(tmpb_) : alu_decrement(tmpb_);
      commit_alu_flags();
      store_rm(result);
      return;
    }
    case 2: // CALL near r/m
      tmpb_ = read_rm(); // 074
      suspend();
      next_clock();
      indirect_ = regs[kSp];
      correct();
      next_clock();
      operand_ = fetch_ip_; // 076
      next_clock();
      near_call_tail(false);
      return;
    case 3: // CALL far m
      tmpc_ = indirect_; // 068
      next_clock();
      indirect_ = static_cast<std::uint16_t>(tmpc_ + 2);
      read(Space::kData, Adjust::kKeep);
      next_clock();
      tmpa_ = operand_; // 06A
      next_clock();
      far_call();
      return;
    case 4: // JMP near r/m
      suspend(); // 0D8
      next_clock();
      fetch_ip_ = read_rm();
      flush();
      return;
    case 5: // JMP far m
      tmpc_ = indirect_; // 0DC
      next_clock();
      indirect_ = static_cast<std::uint16_t>(tmpc_ + 2);
      suspend();
      next_clock();
      fetch_ip_ = tmpb_; // 0DE
      read(Space::kData, Adjust::kKeep);
      next_clock();
      segments[kCs] = operand_;
      flush();
      return;
    default: // PUSH r/m (7 is an alias)
      push_value(kPushOperand);
      return;
    }

  default:
    if ((opcode_ & 0x04) != 0) {
      arithmetic_accumulator();
    } else {
      arithmetic_rm_reg();
    }
    return;
  }
}

} // namespace vitrine::devices
