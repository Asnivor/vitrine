// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2026 Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_VX0/GeneratedCpu.h @ 8b6cb28 (see v30.h)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The V30's 8080 mode, between BRKEM and RETEM: A is AL, BC CX, DE DX, HL BX and SP BP; the flags are PSW's low byte.
// SP stays the native stack pointer, for interrupts. Included by v30.h.

#pragma once

namespace vitrine::devices {

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::decode_8080_operands() {
  using Kind = typename Operand::Kind;
  if (extended_) {
    return;
  }
  constexpr std::array<std::uint8_t, 8> kBytes = {5, 1, 6, 2, 7, 3, 0, 0}; // B C D E H L M A
  constexpr std::array<std::uint8_t, 4> kPairs = {kCx, kDx, kBx, kBp};
  const auto operand = [&](int index) {
    return Operand{index == 6 ? Kind::kMemory : Kind::kByte, kBytes[static_cast<std::size_t>(index)]};
  };
  first_ = operand(opcode_ & 7);
  second_ = operand((opcode_ >> 3) & 7);
  const bool pair = (opcode_ < 0x40 && ((opcode_ & 7) == 1 || (opcode_ & 7) == 3 || (opcode_ & 0xE7) == 2)) ||
                    (opcode_ & 0xCF) == 0xC1 || (opcode_ & 0xCF) == 0xC5;
  if (pair) {
    second_ = {Kind::kWord, kPairs[(opcode_ >> 4) & 3]};
  }
  constexpr std::array<Alu, 8> kArithmetic = {Alu::kAdd, Alu::kAdc, Alu::kSub, Alu::kSbb,
                                              Alu::kAnd, Alu::kXor, Alu::kOr,  Alu::kCmp};
  constexpr std::array<Alu, 4> kRotates = {Alu::kRol, Alu::kRor, Alu::kRcl, Alu::kRcr};
  if (opcode_ < 0x20 && (opcode_ & 7) == 7) {
    decoded_alu_ = kRotates[(opcode_ >> 3) & 3];
  } else if ((opcode_ >= 0x80 && opcode_ < 0xC0) || (opcode_ >= 0xC0 && (opcode_ & 7) == 6)) {
    decoded_alu_ = kArithmetic[(opcode_ >> 3) & 7];
  } else {
    decoded_alu_ = Alu::kPass;
  }
}

// M is read before the first step.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::address_8080() {
  const bool source = opcode_ >= 0x40 && opcode_ < 0xC0 && (opcode_ & 7) == 6;
  const bool step = opcode_ == 0x34 || opcode_ == 0x35;
  if (!source && !step) {
    return;
  }
  set_index(regs[kBx]);
  read(Space::kData);
  do {
    execution_clock();
  } while (request_pending_);
  latch_operand();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::pop_8080(Operand target) {
  word();
  wait_slot();
  set_index(regs[kBp]);
  tmpa_ = regs[kBp];
  read(Space::kData);
  word();
  set_alu(Alu::kIncTwo, Temp::kA);
  word();
  regs[kBp] = result();
  word();
  write_operand(target, take_operand());
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::return_8080() {
  word();
  wait_slot();
  set_index(regs[kBp]);
  suspend();
  read(Space::kData);
  word();
  tmpa_ = regs[kBp];
  set_alu(Alu::kIncTwo, Temp::kA);
  word();
  regs[kBp] = result();
  word();
  wait_flush(true, true);
  flush(take_operand(), true, false, true);
  end_idle();
}

// The end of CALL and RST: SP is already moved, and the return address goes to the stack.
template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::call_8080(std::uint16_t target) {
  word();
  wait_slot();
  set_operand(program_counter());
  write(Space::kData);
  word();
  wait_flush(true, false);
  flush(target, false, false, true);
  end_idle();
}

template <class Link, bool kWordBus>
bool NecV30<Link, kWordBus>::condition_8080() const {
  constexpr std::array<std::uint32_t, 4> kFlags = {x86::kZero, x86::kCarry, x86::kParity, x86::kSign};
  const int code = (opcode_ >> 3) & 7;
  return ((flags_ & kFlags[static_cast<std::size_t>(code >> 1)]) != 0) == ((code & 1) != 0);
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute_8080() {
  if (opcode_ >= 0x40 && opcode_ < 0x80) { // MOV
    word();
    tmpa_ = read_operand(first_);
    word();
    set_index(regs[kBx]);
    word();
    wait_slot();
    write_operand(second_, tmpa_);
    commit_operand();
    end_idle();
    return;
  }
  if (opcode_ >= 0x80 && opcode_ < 0xC0) { // arithmetic with A
    word();
    tmpa_ = read_operand(first_);
    tmpb_ = regs[kAx];
    set_decoded_alu(Temp::kA);
    word();
    set_index(regs[kBx]);
    end();
    word();
    set_reg8(0, result());
    commit_flags();
    finish();
    return;
  }

  switch (opcode_) {
  case 0x00: // NOP
    word();
    end_idle();
    return;
  case 0x02:
  case 0x12: // STAX
    word();
    set_index(read_operand(second_));
    word();
    wait_slot();
    set_operand(regs[kAx]);
    write(Space::kData);
    end_idle();
    return;
  case 0x0A:
  case 0x1A: // LDAX
    word();
    wait_slot();
    set_index(read_operand(second_));
    read(Space::kData);
    word();
    set_reg8(0, take_operand());
    end_idle();
    return;
  case 0x07:
  case 0x0F:
  case 0x17:
  case 0x1F: // RLC, RRC, RAL, RAR
    word();
    count_ = 1;
    word();
    tmpb_ = regs[kAx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    tmpb_ = result();
    (void)repeat_alu(decoded_alu_, Temp::kB, true);
    word();
    set_reg8(0, result());
    end_idle();
    return;
  case 0x22: // SHLD
  case 0x32: // STA
    immediate_word(Temp::kA);
    set_alu(Alu::kPass, Temp::kA);
    word();
    wait_slot();
    set_operand(regs[opcode_ == 0x22 ? kBx : kAx]);
    set_index(result());
    write(Space::kData);
    end_idle();
    return;
  case 0x2A: // LHLD
  case 0x3A: // LDA
    immediate_word(Temp::kA);
    word();
    wait_slot();
    set_index(tmpa_);
    read(Space::kData);
    word();
    if (opcode_ == 0x2A) {
      regs[kBx] = take_operand();
    } else {
      set_reg8(0, take_operand());
    }
    end_idle();
    return;
  case 0x27: // DAA
    word();
    tmpa_ = regs[kAx];
    set_alu(Alu::kAdjustDecimal, Temp::kA);
    word();
    tmpb_ = adjustment();
    set_alu(Alu::kAdd, Temp::kA);
    end();
    word();
    set_reg8(0, result());
    commit_flags();
    finish();
    return;
  case 0x2F: // CMA
    word();
    tmpa_ = regs[kAx];
    set_alu(Alu::kNot, Temp::kA);
    end();
    word();
    set_reg8(0, result());
    finish();
    return;
  case 0xC3: // JMP
    immediate_word(Temp::kA);
    idle(1);
    word();
    wait_flush(true, false);
    flush(tmpa_, false, false, true);
    end_idle();
    return;
  case 0xC9: return_8080(); return;
  case 0xCD: { // CALL
    word();
    tmpa_ = immediate_byte();
    tmpb_ = regs[kBp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (immediate_byte() << 8));
    word();
    regs[kBp] = result();
    set_index(regs[kBp]);
    suspend();
    call_8080(tmpa_);
    return;
  }
  case 0xD3: { // OUT
    word();
    tmpa_ = immediate_byte();
    set_alu(Alu::kPass, Temp::kA);
    word();
    wait_slot();
    set_operand(regs[kAx]);
    set_index(result());
    write(Space::kPort);
    end_idle();
    return;
  }
  case 0xDB: // IN
    word();
    tmpa_ = immediate_byte();
    word();
    wait_slot();
    set_index(tmpa_);
    read(Space::kPort);
    word();
    set_reg8(0, take_operand());
    end_idle();
    return;
  case 0xE3: // XTHL
    word();
    wait_slot();
    set_index(regs[kBp]);
    tmpa_ = regs[kBx];
    read(Space::kData);
    word();
    regs[kBx] = take_operand();
    tmpb_ = regs[kBp];
    set_alu(Alu::kPass, Temp::kB);
    word();
    wait_slot();
    set_operand(tmpa_);
    set_index(result());
    write(Space::kData);
    end_idle();
    return;
  case 0xE9: // PCHL
    word();
    wait_flush(true, false);
    flush(regs[kBx], false, false, true);
    end_idle();
    return;
  case 0xEB: // XCHG
    word();
    tmpa_ = regs[kBx];
    word();
    regs[kBx] = regs[kDx];
    end();
    word();
    regs[kDx] = tmpa_;
    finish();
    return;
  case 0xF1: // POP PSW: A is the high byte there, and the low one in AX
    word();
    wait_slot();
    set_index(regs[kBp]);
    tmpb_ = regs[kAx];
    read(Space::kData);
    word();
    regs[kAx] = take_operand();
    word();
    tmpa_ = swapped_ax();
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (tmpb_ & 0xFF00));
    tmpb_ = regs[kAx];
    set_alu(Alu::kPass, Temp::kB);
    word();
    regs[kAx] = tmpa_;
    tmpa_ = result();
    word();
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (flags_ & 0xFF00));
    tmpb_ = regs[kBp];
    set_alu(Alu::kIncTwo, Temp::kB);
    word();
    write_flags(tmpa_);
    end();
    word();
    regs[kBp] = result();
    finish();
    return;
  case 0xF5: // PUSH PSW
    word();
    tmpa_ = static_cast<std::uint8_t>(flags_);
    tmpb_ = regs[kBp];
    set_alu(Alu::kDecTwo, Temp::kB);
    word();
    set_index(result());
    tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (swapped_ax() & 0xFF00));
    word();
    wait_slot();
    set_operand(tmpa_);
    write(Space::kData);
    end();
    word();
    regs[kBp] = result();
    finish();
    return;
  case 0xF9: // SPHL
    word();
    regs[kBp] = regs[kBx];
    end_idle();
    return;
  default: break;
  }

  if (opcode_ < 0x40) {
    switch (opcode_ & 0x0F) {
    case 0x01: // LXI
      immediate_word(Temp::kA);
      word();
      write_operand(second_, tmpa_);
      end_idle();
      return;
    case 0x03: // INX
    case 0x0B: // DCX
      word();
      tmpb_ = read_operand(second_);
      set_alu((opcode_ & 0x0F) == 0x03 ? Alu::kInc : Alu::kDec, Temp::kB);
      end();
      word();
      write_operand(second_, result());
      finish();
      return;
    case 0x09: // DAD
      word();
      tmpa_ = read_operand(second_);
      tmpb_ = regs[kBx];
      set_alu(Alu::kAdd, Temp::kA);
      word();
      regs[kBx] = result();
      end_idle();
      return;
    case 0x04:
    case 0x05:
    case 0x0C:
    case 0x0D: // INR, DCR
      word();
      tmpb_ = read_operand(second_);
      set_alu((opcode_ & 1) == 0 ? Alu::kInc : Alu::kDec, Temp::kB);
      word();
      set_index(regs[kBx]);
      word();
      wait_slot();
      write_operand(second_, result());
      commit_flags();
      commit_operand();
      end_idle();
      return;
    case 0x06:
    case 0x0E: // MVI
      word();
      tmpa_ = immediate_byte();
      word();
      set_index(regs[kBx]);
      word();
      wait_slot();
      write_operand(second_, tmpa_);
      commit_operand();
      end_idle();
      return;
    default: break;
    }
  } else {
    switch (opcode_ & 7) {
    case 0: // conditional RET
      idle(1);
      word();
      if (!condition_8080()) {
        word();
        end_idle();
        return;
      }
      jump();
      return_8080();
      return;
    case 1:
      if ((opcode_ & 8) == 0) {
        pop_8080(second_);
        return;
      }
      break;
    case 2: // conditional JMP
      immediate_word(Temp::kA);
      word();
      if (!condition_8080()) {
        word();
        end_idle();
        return;
      }
      jump();
      word();
      wait_flush(true, false);
      flush(tmpa_, false, false, true);
      end_idle();
      return;
    case 4: // conditional CALL
      word();
      tmpa_ = immediate_byte();
      tmpb_ = regs[kBp];
      set_alu(Alu::kDecTwo, Temp::kB);
      word();
      tmpa_ = static_cast<std::uint16_t>((tmpa_ & 0xFF) | (immediate_byte() << 8));
      word();
      if (!condition_8080()) {
        word();
        end_idle();
        return;
      }
      jump();
      word();
      regs[kBp] = result();
      set_index(regs[kBp]);
      suspend();
      call_8080(tmpa_);
      return;
    case 5: // PUSH
      if ((opcode_ & 8) == 0) {
        word();
        tmpb_ = regs[kBp];
        set_alu(Alu::kDecTwo, Temp::kB);
        word();
        regs[kBp] = result();
        set_index(regs[kBp]);
        word();
        wait_slot();
        set_operand(read_operand(second_));
        write(Space::kData);
        end_idle();
        return;
      }
      break;
    case 6: // arithmetic with an immediate
      word();
      tmpa_ = immediate_byte();
      tmpb_ = regs[kAx];
      set_decoded_alu(Temp::kA);
      word();
      set_reg8(0, result());
      commit_flags();
      end_idle();
      return;
    case 7: // RST
      word();
      tmpb_ = regs[kBp];
      set_alu(Alu::kDecTwo, Temp::kB);
      word();
      regs[kBp] = result();
      set_index(regs[kBp]);
      suspend();
      call_8080(opcode_ & 0x38);
      return;
    default: break;
    }
  }
  // Undefined: there is no routine, so the microcode runs on through empty words. What the chip does then isn't known.
  idle(16);
  end_idle();
}

template <class Link, bool kWordBus>
void NecV30<Link, kWordBus>::execute_8080_extended() {
  switch (opcode_) {
  case 0xED: // CALLN: a native interrupt routine, whose RETI comes back to 8080 mode
    word();
    tmpb_ = immediate_byte();
    word();
    count_ = 0;
    interrupt_routine(true);
    return;
  case 0xFD: // RETEM
    word();
    wait_slot();
    set_index(regs[kSp]);
    tmpa_ = regs[kSp];
    suspend();
    read(Space::kStack);
    word();
    mode_writable_ = false;
    flags_ |= kModeFlag;
    word();
    return_from_interrupt();
    return;
  default:
    word();
    end_idle();
    return;
  }
}

} // namespace vitrine::devices
