// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2026 Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_VX0/GeneratedCpu.h @ 8b6cb28 (see v30.h)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// NEC's own instructions, after 0Fh: single bits (10-1F), packed decimal strings (20, 22, 26), digit rotates (28, 2A),
// bit fields (31, 33, 39, 3B) and BRKEM (FF). Included by v30.h.

#pragma once

namespace vitrine::devices {

// TEST1, CLR1, SET1 and NOT1, with the bit's number in CL or an immediate.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::bit_operation() {
  const int operation = (opcode_ >> 1) & 3;
  word();
  if ((opcode_ & 8) != 0) {
    tmpa_ = immediate_byte();
  } else {
    tmpa_ = regs[kCx];
  }
  tmpb_ = read_operand(first_);
  set_alu(Alu::kBitMask, Temp::kA);
  word();
  tmpa_ = result();
  if (operation == 0) { // TEST1
    set_alu(Alu::kAnd, Temp::kA);
    word();
    (void)result();
    commit_flags();
    end_idle();
    return;
  }
  if (operation == 1) { // CLR1
    set_alu(Alu::kNot, Temp::kA);
    word();
    tmpa_ = result();
    set_alu(Alu::kAnd, Temp::kA);
  } else {
    set_alu(operation == 2 ? Alu::kOr : Alu::kXor, Temp::kA);
  }
  word();
  wait_slot();
  write_operand(first_, result());
  commit_operand();
  end_idle();
}

// ADD4S, SUB4S and CMP4S: CL digits, two a byte, from DS:SI and ES:DI. SI and DI are put back at the end.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::decimal_string() {
  word();
  tmpa_ = static_cast<std::uint8_t>(regs[kCx]);
  set_alu(Alu::kInc, Temp::kA);
  word();
  tmpb_ = result();
  set_alu(Alu::kShr, Temp::kB);
  word();
  count_ = result();
  flags_ &= static_cast<std::uint16_t>(~x86::kCarry);
  result_negative_ = true; // stays set while every byte of the result is zero
  bool again = true;
  while (again) {
    word();
    wait_slot();
    set_index(regs[kSi]);
    tmpa_ = regs[kSi];
    read(Space::kData);
    word();
    set_alu(Alu::kInc, Temp::kA);
    word();
    regs[kSi] = result();
    word();
    tmpc_ = take_operand();
    word();
    wait_slot();
    set_index(regs[kDi]);
    read(Space::kExtra);

    word();
    tmpb_ = take_operand();
    set_alu(opcode_ == 0x20 ? Alu::kAdc : Alu::kSbb, Temp::kC);
    word();
    tmpb_ = result();
    commit_flags();
    set_alu(Alu::kAdjustDecimal, Temp::kB);
    word();
    tmpa_ = adjustment();
    set_alu(opcode_ == 0x20 ? Alu::kAdd : Alu::kSub, Temp::kA);
    word();
    if (opcode_ != 0x26) {
      wait_slot();
    }
    (void)result(); // the ALU gives it again for the write
    set_index(regs[kDi]);
    commit_flags();
    if (opcode_ != 0x26) {
      write(Space::kExtra);
    }
    word();
    result_negative_ = result_negative_ && alu_zero_;
    word();
    set_operand(result());
    tmpa_ = regs[kDi];
    set_alu(Alu::kInc, Temp::kA);
    word();
    regs[kDi] = result();
    tmpb_ = 0xFFFF;
    --count_;
    again = count_ != 0;
    if (again) {
      jump();
    }
  }
  word();
  tmpa_ = static_cast<std::uint8_t>(regs[kCx]);
  set_alu(Alu::kAdd, Temp::kB);

  // Z for the whole string, unless there was a carry.
  word();
  if ((flags_ & x86::kCarry) != 0) {
    jump();
  } else {
    word();
    tmpb_ = 1;
    if (!result_negative_) {
      jump();
    } else {
      word();
      tmpb_ = 0;
    }
  }
  word();
  (void)result();
  commit_flags();
  set_alu(Alu::kInc, Temp::kA);
  word();
  tmpb_ = result();
  set_alu(Alu::kShr, Temp::kB);
  word();
  tmpa_ = result();
  tmpb_ = regs[kDi];
  set_alu(Alu::kSub, Temp::kA);
  word();
  regs[kDi] = result();
  tmpb_ = regs[kSi];
  end();
  word();
  regs[kSi] = result();
  finish();
}

// ROL4 and ROR4: a digit goes round between AL's low half and the operand. A right turn is eight turns left of the
// twelve bits. AH comes out changed.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::rotate_digit(bool right) {
  word();
  count_ = right ? 8 : 4;
  word();
  tmpb_ = extended(read_operand(first_));
  word();
  tmpb_ = static_cast<std::uint16_t>((tmpb_ & 0xFF) | (swapped_ax() & 0xFF00));
  set_alu(Alu::kPass, Temp::kB);
  do {
    word();
    tmpb_ = result();
  } while (repeat_alu(Alu::kRol12, Temp::kB));
  word();
  write_operand(first_, tmpb_);
  set_alu(Alu::kPass, Temp::kB);
  word();
  wait_slot();
  tmpa_ = regs[kAx];
  commit_operand();
  word();
  regs[kAx] = tmpb_;
  word();
  tmpb_ = swapped_ax();
  word();
  tmpb_ = static_cast<std::uint16_t>((tmpb_ & 0xFF) | (tmpa_ & 0xFF00));
  end();
  word();
  regs[kAx] = tmpb_;
  finish();
}

// INS: the low bits of AX into a bit field at ES:DI. The first operand is the bit offset, which moves on with DI.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::insert_bits() {
  word();
  tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
  set_alu(Alu::kPass, Temp::kA);
  word();
  (void)result();
  count_ = tmpa_;
  word();
  tmpc_ = 0;
  if (alu_zero_) {
    jump();
  } else {
    word();
    wait_slot();
    set_index(regs[kDi]);
    read(Space::kExtra);
    word();
    tmpb_ = take_operand();
    set_alu(Alu::kPass, Temp::kB);
    do {
      word();
      tmpb_ = result();
    } while (repeat_multiply());
  }
  word();
  set_operand(tmpa_);
  word();
  if (opcode_ == 0x39) {
    tmpa_ = immediate_byte();
  } else {
    tmpa_ = static_cast<std::uint8_t>(read_operand(second_));
  }
  set_alu(Alu::kInc, Temp::kA);
  word();
  tmpb_ = result();
  tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
  set_alu(Alu::kAdd, Temp::kA);
  word();
  tmpc_ = result();
  word();
  count_ = tmpb_;
  word();
  tmpb_ = 15;
  set_alu(Alu::kAnd, Temp::kC);
  word();
  tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
  word();
  write_operand(first_, result());
  set_alu(Alu::kSub, Temp::kC);
  word();
  (void)result();
  tmpb_ = regs[kAx];
  commit_flags();
  far_jump();

  word();
  set_index(regs[kDi]);
  if (!alu_carry()) {
    // The field ends inside this word.
    jump();
    word();
  } else {
    word();
    tmpb_ = 16;
    set_alu(Alu::kSub, Temp::kA);
    word();
    count_ = result();
    word();
    operand_valid_ = false;
    tmpa_ = operand_;
    word();
    tmpc_ = 0;
    tmpb_ = regs[kAx];
    set_alu(Alu::kPass, Temp::kB);
    do {
      word();
      tmpb_ = result();
    } while (repeat_multiply());
    word();
    tmpc_ = regs[kDi];
    set_alu(Alu::kPass, Temp::kC);
    word();
    wait_slot();
    set_index(regs[kDi]);
    write(Space::kExtra);
    word();
    set_operand(tmpa_);
    word();
    tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
    set_alu(Alu::kIncTwo, Temp::kC);
    word();
    regs[kDi] = result();
    set_alu(Alu::kPass, Temp::kA);
    word();
    (void)result();
    count_ = tmpa_;
    word();
    tmpc_ = 0;
    if (alu_zero_) {
      word();
      write_operand(first_, result());
      end_idle();
      return;
    }
    jump();
    word();
  }
  word();
  wait_slot();
  set_index(regs[kDi]);
  read(Space::kExtra);

  word();
  operand_valid_ = false;
  tmpa_ = operand_;
  set_alu(Alu::kPass, Temp::kB);
  do {
    word();
    tmpb_ = result();
  } while (repeat_multiply());
  word();
  tmpc_ = tmpa_;
  word();
  tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
  word();
  count_ = tmpa_;
  word();
  tmpb_ = take_operand();
  set_alu(Alu::kPass, Temp::kB);
  do {
    word();
    tmpb_ = result();
  } while (repeat_alu(Alu::kShr, Temp::kB));
  word();
  count_ = tmpa_;
  set_alu(Alu::kPass, Temp::kC);
  word();
  {
    const std::uint16_t field = result();
    set_index(regs[kDi]);
    tmpa_ = field;
  }
  word();
  tmpc_ = 0;
  do {
    word();
    tmpb_ = result();
  } while (repeat_divide());
  word();
  wait_slot();
  set_operand(tmpb_);
  write(Space::kExtra);
  end_idle();
}

// EXT: a bit field at DS:SI into AX.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::extract_bits() {
  word();
  tmpc_ = 15;
  set_alu(Alu::kPass, Temp::kC);
  word();
  if (opcode_ == 0x3B) {
    const std::uint8_t length = immediate_byte();
    tmpb_ = result();
    tmpa_ = length;
    word();
    set_alu(Alu::kSub, Temp::kA);
    word();
    regs[kAx] = result();
    set_alu(Alu::kPass, Temp::kA);
  } else {
    const std::uint16_t fifteen = result();
    tmpa_ = static_cast<std::uint8_t>(read_operand(second_));
    tmpb_ = fifteen;
    set_alu(Alu::kSub, Temp::kA);
    word();
    regs[kAx] = result();
    set_alu(Alu::kPass, Temp::kA);
    word();
  }
  word();
  wait_slot();
  tmpb_ = result();
  set_index(regs[kSi]);
  read(Space::kData);
  word();
  tmpa_ = static_cast<std::uint8_t>(read_operand(first_));
  set_alu(Alu::kAdd, Temp::kA);
  word();
  tmpa_ = result();
  tmpb_ = tmpc_;
  set_alu(Alu::kAnd, Temp::kA);
  word();
  count_ = result();
  set_alu(Alu::kSub, Temp::kA);
  word();
  (void)result();
  tmpb_ = regs[kSi];
  commit_flags();
  set_alu(Alu::kIncTwo, Temp::kB);
  word();
  tmpc_ = take_operand();
  bool second_word = true;
  if (alu_zero_) {
    jump();
  } else {
    word();
    if (!alu_carry()) {
      jump();
      second_word = false;
    }
  }
  if (second_word) {
    word();
    const bool zero = alu_zero_;
    regs[kSi] = result();
    set_index(regs[kSi]);
    if (zero) {
      jump();
    } else {
      word();
      wait_slot();
      tmpa_ = tmpc_;
      read(Space::kData);
      word();
      tmpc_ = take_operand();
    }
  }
  word();
  tmpb_ = count_;
  set_alu(Alu::kInc, Temp::kB);
  word();
  count_ = result();
  tmpb_ = count_;
  set_alu(Alu::kAdjustAscii, Temp::kB);
  extract_tail();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::extract_tail() {
  word();
  (void)result();
  set_alu(Alu::kPass, Temp::kC);
  word();
  {
    const std::uint16_t field = result();
    write_operand(first_, tmpb_);
    tmpb_ = field;
  }
  word();
  tmpc_ = 0;
  set_alu(Alu::kPass, Temp::kB);
  do {
    word();
    tmpb_ = result();
  } while (repeat_multiply());
  word();
  tmpb_ = regs[kAx];
  set_alu(Alu::kPass, Temp::kB);
  word();
  count_ = result();
  word();
  tmpb_ = 0;
  if (alu_zero_) {
    jump();
  } else {
    do {
      word();
      tmpb_ = result();
    } while (repeat_multiply());
  }
  word();
  regs[kAx] = tmpa_;
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute_extended() {
  if (opcode_ >= 0x10 && opcode_ <= 0x1F) {
    bit_operation();
    return;
  }
  switch (opcode_) {
  case 0x20:
  case 0x22:
  case 0x26: decimal_string(); return;
  case 0x28: rotate_digit(false); return;
  case 0x2A: rotate_digit(true); return;
  case 0x31:
  case 0x39: insert_bits(); return;
  case 0x33:
  case 0x3B: extract_bits(); return;
  case 0xFF: // BRKEM
    word();
    tmpb_ = immediate_byte();
    word();
    count_ = 1;
    interrupt_routine(true);
    return;
  default: // undefined: what the chip does with these isn't known
    word();
    end_idle();
    return;
  }
}

} // namespace vitrine::devices
