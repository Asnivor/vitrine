// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/cpu/m6502/m740.cpp, om740.lst, dm740.lst
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Link>
void M740<Link>::reset() {
  reset_pending_ = true;
  waiting_ = false;
}

template <class Link>
std::uint16_t M740<Link>::fetch16() {
  const std::uint8_t low = fetch();
  const std::uint8_t high = fetch();
  return static_cast<std::uint16_t>(low | (high << 8));
}

template <class Link>
std::uint16_t M740<Link>::read16_zero_page(std::uint8_t pointer) {
  const std::uint8_t low = link_.read(pointer);
  const std::uint8_t high = link_.read(static_cast<std::uint8_t>(pointer + 1));
  return static_cast<std::uint16_t>(low | (high << 8));
}

// ---- addressing: unlike a 6502, an indexed read always takes the extra cycle ----

template <class Link>
std::uint16_t M740<Link>::zero_page_indexed(std::uint8_t index) {
  const std::uint8_t base = fetch();
  link_.idle();
  return static_cast<std::uint8_t>(base + index);
}

template <class Link>
std::uint16_t M740<Link>::absolute_indexed(std::uint8_t index) {
  const std::uint16_t base = fetch16();
  link_.idle();
  return static_cast<std::uint16_t>(base + index);
}

template <class Link>
std::uint16_t M740<Link>::indirect_x() {
  const std::uint8_t base = fetch();
  link_.idle();
  return read16_zero_page(static_cast<std::uint8_t>(base + x));
}

template <class Link>
std::uint16_t M740<Link>::indirect_y() {
  const std::uint16_t base = read16_zero_page(fetch());
  link_.idle();
  return static_cast<std::uint16_t>(base + y);
}

template <class Link>
std::uint16_t M740<Link>::accumulator_address(std::uint8_t mode) {
  switch (mode) {
  case 0:
    return indirect_x();
  case 1:
    return fetch();
  case 3:
    return fetch16();
  case 4:
    return indirect_y();
  case 5:
    return zero_page_indexed(x);
  case 6:
    return absolute_indexed(y);
  default:
    return absolute_indexed(x);
  }
}

// ---- arithmetic ----

template <class Link>
void M740<Link>::set_nz(std::uint8_t value) {
  set_flag(kZero, value == 0);
  set_flag(kNegative, (value & 0x80) != 0);
}

template <class Link>
void M740<Link>::compare(std::uint8_t left, std::uint8_t right) {
  set_flag(kCarry, left >= right);
  set_nz(static_cast<std::uint8_t>(left - right));
}

template <class Link>
std::uint8_t M740<Link>::add(std::uint8_t left, std::uint8_t right) {
  const unsigned carry = (p & kCarry) != 0 ? 1u : 0u;
  const unsigned sum = left + right + carry;
  set_flag(kZero, (sum & 0xFF) == 0);
  if ((p & kDecimal) == 0) {
    set_flag(kNegative, (sum & 0x80) != 0);
    set_flag(kOverflow, (~(left ^ right) & (left ^ sum) & 0x80) != 0);
    set_flag(kCarry, sum > 0xFF);
    return static_cast<std::uint8_t>(sum);
  }
  // Decimal, as the NMOS 6502 does it: N and V come from the high digit before its correction.
  unsigned low = (left & 15u) + (right & 15u) + carry;
  if (low > 9) {
    low += 6;
  }
  unsigned high = (left >> 4) + (right >> 4) + (low > 15 ? 1u : 0u);
  set_flag(kNegative, (high & 8) != 0);
  set_flag(kOverflow, (~(left ^ right) & (left ^ (high << 4)) & 0x80) != 0);
  if (high > 9) {
    high += 6;
  }
  set_flag(kCarry, high > 15);
  return static_cast<std::uint8_t>((high << 4) | (low & 15));
}

template <class Link>
std::uint8_t M740<Link>::subtract(std::uint8_t left, std::uint8_t right) {
  const int borrow = (p & kCarry) != 0 ? 0 : 1;
  const int difference = left - right - borrow;
  const auto binary = static_cast<std::uint8_t>(difference);
  set_nz(binary);
  set_flag(kOverflow, ((left ^ right) & (left ^ binary) & 0x80) != 0);
  set_flag(kCarry, difference >= 0);
  if ((p & kDecimal) == 0) {
    return binary;
  }
  int low = (left & 15) - (right & 15) - borrow;
  int high = (left >> 4) - (right >> 4);
  if (low < 0) {
    low -= 6;
    --high;
  }
  if (high < 0) {
    high -= 6;
  }
  return static_cast<std::uint8_t>((high << 4) | (low & 15));
}

template <class Link>
std::uint8_t M740<Link>::combine(Operation operation, std::uint8_t left, std::uint8_t right) {
  std::uint8_t result = 0;
  switch (operation) {
  case Operation::Or:
    result = left | right;
    break;
  case Operation::And:
    result = left & right;
    break;
  case Operation::Eor:
    result = left ^ right;
    break;
  case Operation::Adc:
    return add(left, right);
  case Operation::Sbc:
    return subtract(left, right);
  case Operation::Lda:
  case Operation::Sta:
  case Operation::Cmp:
    result = right;
    break;
  }
  set_nz(result);
  return result;
}

// ASL, ROL, LSR, ROR, (STX, LDX), DEC, INC: an opcode's top three bits.
template <class Link>
std::uint8_t M740<Link>::modify(std::uint8_t operation, std::uint8_t value) {
  const bool carry = (p & kCarry) != 0;
  std::uint8_t result = value;
  switch (operation) {
  case 0:
    set_flag(kCarry, (value & 0x80) != 0);
    result = static_cast<std::uint8_t>(value << 1);
    break;
  case 1:
    set_flag(kCarry, (value & 0x80) != 0);
    result = static_cast<std::uint8_t>((value << 1) | (carry ? 1 : 0));
    break;
  case 2:
    set_flag(kCarry, (value & 0x01) != 0);
    result = static_cast<std::uint8_t>(value >> 1);
    break;
  case 3:
    set_flag(kCarry, (value & 0x01) != 0);
    result = static_cast<std::uint8_t>((value >> 1) | (carry ? 0x80 : 0));
    break;
  case 6:
    result = static_cast<std::uint8_t>(value - 1);
    break;
  default:
    result = static_cast<std::uint8_t>(value + 1);
    break;
  }
  set_nz(result);
  return result;
}

// ---- instructions ----

template <class Link>
void M740<Link>::branch(bool taken) {
  const auto offset = static_cast<std::int8_t>(fetch());
  if (taken) {
    link_.idle();
    link_.idle();
    pc = static_cast<std::uint16_t>(pc + offset);
  }
}

template <class Link>
void M740<Link>::accumulator_instruction(std::uint8_t opcode) {
  const auto operation = static_cast<Operation>(opcode >> 5);
  const auto mode = static_cast<std::uint8_t>((opcode >> 2) & 7);
  const bool immediate = mode == 2;
  if (operation == Operation::Sta) {
    if (immediate) { // $89, which would store to an immediate operand: two cycles and no effect
      fetch();
      return;
    }
    const std::uint16_t address = accumulator_address(mode);
    link_.idle();
    link_.write(address, a);
    return;
  }
  const std::uint8_t value = immediate ? fetch() : link_.read(accumulator_address(mode));
  if ((p & kIndexMode) == 0) {
    if (operation == Operation::Cmp) {
      compare(a, value);
    } else {
      a = combine(operation, a, value);
    }
    return;
  }
  // T set: the zero-page byte at X stands in for the accumulator.
  if (operation == Operation::Cmp) {
    compare(link_.read(x), value);
    return;
  }
  std::uint8_t left = 0;
  if (operation != Operation::Lda) {
    left = link_.read(x);
  }
  link_.idle();
  link_.write(x, combine(operation, left, value));
}

template <class Link>
void M740<Link>::modify_instruction(std::uint8_t opcode) {
  std::uint16_t address = 0;
  switch ((opcode >> 2) & 7) {
  case 1:
    address = fetch();
    break;
  case 3:
    address = fetch16();
    break;
  case 5:
    address = zero_page_indexed(x);
    break;
  default:
    address = absolute_indexed(x);
    break;
  }
  const std::uint8_t value = link_.read(address);
  link_.idle();
  link_.write(address, modify(static_cast<std::uint8_t>(opcode >> 5), value));
}

// Columns 3, 7, B and F: BBS, BBC, SEB and CLB on the accumulator (3, B) or a zero-page byte (7, F).
template <class Link>
void M740<Link>::bit_instruction(std::uint8_t opcode) {
  const auto mask = static_cast<std::uint8_t>(1u << (opcode >> 5));
  const bool clear = (opcode & 0x10) != 0;
  switch (opcode & 0x0F) {
  case 0x03:
  case 0x07: {
    std::uint8_t value = a;
    if ((opcode & 4) != 0) {
      value = link_.read(fetch());
      link_.idle();
    } else {
      link_.idle();
      link_.idle();
    }
    branch(((value & mask) != 0) != clear);
    break;
  }
  case 0x0B:
    link_.idle();
    a = static_cast<std::uint8_t>(clear ? (a & ~mask) : (a | mask));
    break;
  default: {
    const std::uint8_t address = fetch();
    const std::uint8_t value = link_.read(address);
    link_.idle();
    link_.write(address, static_cast<std::uint8_t>(clear ? (value & ~mask) : (value | mask)));
    break;
  }
  }
}

template <class Link>
void M740<Link>::interrupt(std::uint16_t vector, bool from_brk) {
  if (from_brk) {
    fetch();
  } else {
    link_.idle();
    link_.idle();
  }
  push(static_cast<std::uint8_t>(pc >> 8));
  push(static_cast<std::uint8_t>(pc));
  push(static_cast<std::uint8_t>(from_brk ? (p | kBreak) : (p & ~kBreak)));
  const std::uint8_t low = link_.read(vector);
  const std::uint8_t high = link_.read(static_cast<std::uint16_t>(vector + 1));
  pc = static_cast<std::uint16_t>(low | (high << 8));
  p |= kIrqDisable;
}

template <class Link>
void M740<Link>::other_instruction(std::uint8_t opcode) {
  const auto implied = [&] { link_.idle(); };
  const auto load = [&](std::uint8_t& target, std::uint8_t value) {
    target = value;
    set_nz(value);
  };
  const auto store = [&](std::uint16_t address, std::uint8_t value) {
    link_.idle();
    link_.write(address, value);
  };
  const auto push_return = [&] {
    link_.idle();
    push(static_cast<std::uint8_t>(pc >> 8));
    push(static_cast<std::uint8_t>(pc));
  };

  switch (opcode) {
  // ---- flow ----
  case 0x00: // BRK
    interrupt(brk_vector_, true);
    break;
  case 0x20: { // JSR abs
    const std::uint8_t low = fetch();
    push_return();
    const std::uint8_t high = link_.read(pc);
    pc = static_cast<std::uint16_t>(low | (high << 8));
    break;
  }
  case 0x02: { // JSR (zp)
    const std::uint8_t pointer = link_.read(pc); // the return address is this byte's, as RTS adds one
    push_return();
    pc = read16_zero_page(pointer);
    break;
  }
  case 0x22: { // JSR \sp: the special page, $FF00
    const std::uint8_t low = link_.read(pc);
    push_return();
    pc = static_cast<std::uint16_t>(0xFF00 | low);
    break;
  }
  case 0x40: // RTI
    implied();
    link_.idle();
    p = static_cast<std::uint8_t>(pull() | kBreak);
    irq_inhibited_ = (p & kIrqDisable) != 0; // unlike PLP's, RTI's I counts at once
    {
      const std::uint8_t low = pull();
      const std::uint8_t high = pull();
      pc = static_cast<std::uint16_t>(low | (high << 8));
    }
    break;
  case 0x60: { // RTS
    implied();
    link_.idle();
    const std::uint8_t low = pull();
    const std::uint8_t high = pull();
    link_.idle();
    pc = static_cast<std::uint16_t>((low | (high << 8)) + 1);
    break;
  }
  case 0x4C: // JMP abs
    pc = fetch16();
    break;
  case 0x6C: { // JMP (abs), which wraps within the page as the 6502's does
    const std::uint16_t pointer = fetch16();
    const std::uint8_t low = link_.read(pointer);
    const auto next = static_cast<std::uint16_t>((pointer & 0xFF00) | ((pointer + 1) & 0xFF));
    const std::uint8_t high = link_.read(next);
    pc = static_cast<std::uint16_t>(low | (high << 8));
    break;
  }
  case 0xB2: // JMP (zp)
    pc = read16_zero_page(fetch());
    break;
  case 0x80: // BRA
    branch(true);
    break;
  case 0x10:
    branch((p & kNegative) == 0);
    break;
  case 0x30:
    branch((p & kNegative) != 0);
    break;
  case 0x50:
    branch((p & kOverflow) == 0);
    break;
  case 0x70:
    branch((p & kOverflow) != 0);
    break;
  case 0x90:
    branch((p & kCarry) == 0);
    break;
  case 0xB0:
    branch((p & kCarry) != 0);
    break;
  case 0xD0:
    branch((p & kZero) == 0);
    break;
  case 0xF0:
    branch((p & kZero) != 0);
    break;
  case 0x42: // STP: the oscillator stops until an interrupt
  case 0xC2: // WIT: the processor's clock stops until an interrupt
    implied();
    waiting_ = true;
    break;

  // ---- flags ----
  case 0x12: // CLT
    implied();
    set_flag(kIndexMode, false);
    break;
  case 0x32: // SET
    implied();
    set_flag(kIndexMode, true);
    break;
  case 0x18:
    implied();
    set_flag(kCarry, false);
    break;
  case 0x38:
    implied();
    set_flag(kCarry, true);
    break;
  case 0x58:
    implied();
    set_flag(kIrqDisable, false);
    break;
  case 0x78:
    implied();
    set_flag(kIrqDisable, true);
    break;
  case 0xB8:
    implied();
    set_flag(kOverflow, false);
    break;
  case 0xD8:
    implied();
    set_flag(kDecimal, false);
    break;
  case 0xF8:
    implied();
    set_flag(kDecimal, true);
    break;

  // ---- the stack ----
  case 0x08: // PHP
    implied();
    push(static_cast<std::uint8_t>(p | kBreak));
    break;
  case 0x28: // PLP
    implied();
    link_.idle();
    p = static_cast<std::uint8_t>(pull() | kBreak);
    break;
  case 0x48: // PHA
    implied();
    push(a);
    break;
  case 0x68: // PLA
    implied();
    link_.idle();
    load(a, pull());
    break;

  // ---- registers ----
  case 0x0A:
  case 0x2A:
  case 0x4A:
  case 0x6A:
    implied();
    a = modify(static_cast<std::uint8_t>(opcode >> 5), a);
    break;
  case 0x1A: // DEC A
    implied();
    load(a, static_cast<std::uint8_t>(a - 1));
    break;
  case 0x3A: // INC A
    implied();
    load(a, static_cast<std::uint8_t>(a + 1));
    break;
  case 0x88:
    implied();
    load(y, static_cast<std::uint8_t>(y - 1));
    break;
  case 0xC8:
    implied();
    load(y, static_cast<std::uint8_t>(y + 1));
    break;
  case 0xCA:
    implied();
    load(x, static_cast<std::uint8_t>(x - 1));
    break;
  case 0xE8:
    implied();
    load(x, static_cast<std::uint8_t>(x + 1));
    break;
  case 0x8A:
    implied();
    load(a, x);
    break;
  case 0x98:
    implied();
    load(a, y);
    break;
  case 0xA8:
    implied();
    load(y, a);
    break;
  case 0xAA:
    implied();
    load(x, a);
    break;
  case 0xBA:
    implied();
    load(x, s);
    break;
  case 0x9A:
    implied();
    s = x;
    break;

  // ---- X and Y with memory ----
  case 0xA0:
    load(y, fetch());
    break;
  case 0xA4:
    load(y, link_.read(fetch()));
    break;
  case 0xAC:
    load(y, link_.read(fetch16()));
    break;
  case 0xB4:
    load(y, link_.read(zero_page_indexed(x)));
    break;
  case 0xBC:
    load(y, link_.read(absolute_indexed(x)));
    break;
  case 0xA2:
    load(x, fetch());
    break;
  case 0xA6:
    load(x, link_.read(fetch()));
    break;
  case 0xAE:
    load(x, link_.read(fetch16()));
    break;
  case 0xB6:
    load(x, link_.read(zero_page_indexed(y)));
    break;
  case 0xBE:
    load(x, link_.read(absolute_indexed(y)));
    break;
  case 0x84:
    store(fetch(), y);
    break;
  case 0x8C:
    store(fetch16(), y);
    break;
  case 0x94:
    store(zero_page_indexed(x), y);
    break;
  case 0x86:
    store(fetch(), x);
    break;
  case 0x8E:
    store(fetch16(), x);
    break;
  case 0x96:
    store(zero_page_indexed(y), x);
    break;
  case 0xC0:
    compare(y, fetch());
    break;
  case 0xC4:
    compare(y, link_.read(fetch()));
    break;
  case 0xCC:
    compare(y, link_.read(fetch16()));
    break;
  case 0xE0:
    compare(x, fetch());
    break;
  case 0xE4:
    compare(x, link_.read(fetch()));
    break;
  case 0xEC:
    compare(x, link_.read(fetch16()));
    break;

  // ---- memory ----
  case 0x24:
  case 0x2C: { // BIT
    const std::uint8_t value = link_.read(opcode == 0x24 ? fetch() : fetch16());
    set_flag(kZero, (a & value) == 0);
    set_flag(kNegative, (value & 0x80) != 0);
    set_flag(kOverflow, (value & 0x40) != 0);
    break;
  }
  case 0x3C: { // LDM #imm, zp
    const std::uint8_t value = fetch();
    link_.write(fetch(), value);
    break;
  }
  case 0x44: { // COM zp
    const std::uint8_t address = fetch();
    const auto value = static_cast<std::uint8_t>(link_.read(address) ^ 0xFF);
    link_.idle();
    set_nz(value);
    link_.write(address, value);
    break;
  }
  case 0x64: // TST zp
    set_nz(link_.read(fetch()));
    break;
  case 0x82: { // RRF zp: the byte's halves exchanged, no flags
    const std::uint8_t address = fetch();
    const std::uint8_t value = link_.read(address);
    for (int cycle = 0; cycle < 4; ++cycle) {
      link_.idle();
    }
    link_.write(address, static_cast<std::uint8_t>((value << 4) | (value >> 4)));
    break;
  }

  default: // NOP, and the codes the data book leaves out
    switch (opcode & 0x1F) {
    case 0x02:
    case 0x00:
      fetch();
      break;
    case 0x04:
      link_.read(fetch());
      break;
    case 0x14:
      link_.read(zero_page_indexed(x));
      break;
    case 0x0C:
      link_.read(fetch16());
      break;
    case 0x1C:
    case 0x1E:
      link_.read(absolute_indexed(x));
      break;
    default:
      implied();
      break;
    }
    break;
  }
}

template <class Link>
void M740<Link>::execute() {
  if (reset_pending_) {
    reset_pending_ = false;
    p = static_cast<std::uint8_t>(p | kIrqDisable);
    set_flag(kIndexMode, false);
    s = 0xFF;
    for (int cycle = 0; cycle < 5; ++cycle) {
      link_.idle();
    }
    const std::uint8_t low = link_.read(0xFFFE);
    const std::uint8_t high = link_.read(0xFFFF);
    pc = static_cast<std::uint16_t>(low | (high << 8));
    irq_inhibited_ = true;
    return;
  }
  if (waiting_) {
    if (interrupt_vector_ == 0) {
      link_.idle();
      return;
    }
    waiting_ = false;
  }
  // CLI, SEI and PLP change I after the point where interrupts are sampled, so the next instruction still sees the old
  // value.
  const bool inhibited = irq_inhibited_;
  irq_inhibited_ = (p & kIrqDisable) != 0;
  if (interrupt_vector_ != 0 && !inhibited && !irq_inhibited_) {
    interrupt(interrupt_vector_, false);
    irq_inhibited_ = true;
    return;
  }
  const std::uint8_t opcode = fetch();
  if ((opcode & 3) == 1) {
    accumulator_instruction(opcode);
  } else if ((opcode & 3) == 3) {
    bit_instruction(opcode);
  } else if ((opcode & 7) == 6 && (opcode >> 5) != 4 && (opcode >> 5) != 5) {
    modify_instruction(opcode);
  } else {
    other_instruction(opcode);
  }
}

template <class Link>
void M740<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("M740", 1, [&] {
    archive.sync("PC", pc);
    archive.sync("A", a);
    archive.sync("X", x);
    archive.sync("Y", y);
    archive.sync("S", s);
    archive.sync("P", p);
    archive.sync("InterruptVector", interrupt_vector_);
    archive.sync("ResetPending", reset_pending_);
    archive.sync("Waiting", waiting_);
    archive.sync("IrqInhibited", irq_inhibited_);
  });
}

} // namespace vitrine::devices
