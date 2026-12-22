// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// W65816<Link>'s implementation (included by w65816.h).

namespace vitrine::devices {

template <class Link>
void W65816<Link>::power_on() {
  a = x = y = d = pc = 0;
  s = 0x01FF;
  pbr = dbr = 0;
  p = kMemory8 | kIndex8 | kIrqDisable;
  e = true;
  bus_address_ = 0;
  instruction_address_ = 0;
  nmi_latch_ = abort_latch_ = abort_due_ = false;
  interrupt_pending_ = false;
  waiting_ = stopped_ = memory_lock_ = false;
  reset_pending_ = true;
}

template <class Link>
void W65816<Link>::set_p(std::uint8_t value) {
  p = value;
  if (e) {
    p |= kMemory8 | kIndex8;
  }
  if (index8()) {
    x &= 0xFF;
    y &= 0xFF;
  }
}

template <class Link>
void W65816<Link>::set_e(bool emulation) {
  e = emulation;
  if (e) {
    s = static_cast<std::uint16_t>(0x0100 | (s & 0xFF));
  }
  set_p(p);
}

template <class Link>
void W65816<Link>::start_clean() {
  reset_pending_ = interrupt_pending_ = false;
  nmi_latch_ = abort_latch_ = abort_due_ = false;
  waiting_ = stopped_ = false;
}

// ---- the cycles ----

template <class Link>
void W65816<Link>::begin_cycle() {
  interrupt_pending_ = nmi_latch_ || (irq_line_ && (p & kIrqDisable) == 0);
  ++cycles;
}

template <class Link>
std::uint8_t W65816<Link>::read(std::uint32_t address, W65816Read kind) {
  begin_cycle();
  bus_address_ = address;
  return link_.read(address, kind);
}

template <class Link>
void W65816<Link>::write(std::uint32_t address, std::uint8_t value) {
  begin_cycle();
  bus_address_ = address;
  link_.write(address, value);
}

template <class Link>
void W65816<Link>::internal_at(std::uint32_t address) {
  begin_cycle();
  bus_address_ = address;
  link_.internal(address);
}

// PC wraps within its bank.
template <class Link>
std::uint8_t W65816<Link>::fetch() {
  const std::uint8_t value = read(program_address(), W65816Read::Program);
  ++pc;
  return value;
}

template <class Link>
std::uint16_t W65816<Link>::fetch16() {
  const std::uint8_t low = fetch();
  return static_cast<std::uint16_t>(low | (fetch() << 8));
}

// ---- the stack ----

template <class Link>
void W65816<Link>::push8(std::uint8_t value) {
  write(s, value);
  s = e ? static_cast<std::uint16_t>(0x0100 | ((s - 1) & 0xFF)) : static_cast<std::uint16_t>(s - 1);
}

template <class Link>
std::uint8_t W65816<Link>::pull8() {
  s = e ? static_cast<std::uint16_t>(0x0100 | ((s + 1) & 0xFF)) : static_cast<std::uint16_t>(s + 1);
  return read(s);
}

template <class Link>
void W65816<Link>::push8_long(std::uint8_t value) {
  write(s, value);
  --s;
}

template <class Link>
std::uint8_t W65816<Link>::pull8_long() {
  ++s;
  return read(s);
}

template <class Link>
void W65816<Link>::end_long_stack() {
  if (e) {
    s = static_cast<std::uint16_t>(0x0100 | (s & 0xFF));
  }
}

// PHA, PHX, PHY and PHP
template <class Link>
void W65816<Link>::push_register(std::uint16_t value, bool wide) {
  internal_pc();
  if (wide) {
    push8(static_cast<std::uint8_t>(value >> 8));
  }
  push8(static_cast<std::uint8_t>(value));
}

template <class Link>
std::uint16_t W65816<Link>::pull_register(bool wide) {
  internal_pc();
  internal_pc();
  std::uint16_t value = pull8();
  if (wide) {
    value = static_cast<std::uint16_t>(value | (pull8() << 8));
  }
  return value;
}

// ---- addressing ----

// The direct page is in bank 0. In emulation mode with D page-aligned, the 6502's own modes wrap within the page.
template <class Link>
std::uint32_t W65816<Link>::direct(std::uint16_t offset) const {
  if (e && (d & 0xFF) == 0) {
    return static_cast<std::uint32_t>(d | (offset & 0xFF));
  }
  return static_cast<std::uint32_t>(d + offset) & 0xFFFF;
}

// The direct page offset, and the cycle that adding D takes when its low byte isn't zero.
template <class Link>
std::uint16_t W65816<Link>::fetch_direct() {
  const std::uint16_t offset = fetch();
  if ((d & 0xFF) != 0) {
    internal();
  }
  return offset;
}

template <class Link>
std::uint16_t W65816<Link>::read_direct_pointer(std::uint16_t offset) {
  const std::uint8_t low = read(direct(offset));
  return static_cast<std::uint16_t>(low | (read(direct(static_cast<std::uint16_t>(offset + 1))) << 8));
}

// [dp]: a 65816 mode, which never wraps within the page.
template <class Link>
std::uint32_t W65816<Link>::read_direct_long_pointer() {
  const std::uint16_t offset = fetch_direct();
  const auto address = static_cast<std::uint16_t>(d + offset);
  std::uint32_t pointer = read(address);
  pointer |= static_cast<std::uint32_t>(read(static_cast<std::uint16_t>(address + 1))) << 8;
  pointer |= static_cast<std::uint32_t>(read(static_cast<std::uint16_t>(address + 2))) << 16;
  return pointer;
}

// Adding an index to a 16-bit address takes a cycle for a write, for 16-bit index registers and when the sum crosses
// a page. The bus shows the sum before its carry into the high byte.
template <class Link>
void W65816<Link>::index_penalty(std::uint32_t base, std::uint16_t index, Access access) {
  const std::uint32_t sum = (base & 0xFFFF) + index;
  const bool crosses = ((base ^ sum) & 0xFF00) != 0;
  if (access == Access::Write || !index8() || crosses) {
    internal_at((base & 0xFFFF00) | (sum & 0xFF));
  }
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_operand() {
  return {direct(fetch_direct()), true};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_indexed(std::uint16_t index) {
  const std::uint16_t offset = fetch_direct();
  internal();
  return {direct(static_cast<std::uint16_t>(offset + index)), true};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_indexed_indirect() {
  const std::uint16_t offset = fetch_direct();
  internal();
  const std::uint16_t pointer = read_direct_pointer(static_cast<std::uint16_t>(offset + x));
  return {(static_cast<std::uint32_t>(dbr) << 16) | pointer, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_indirect() {
  const std::uint16_t pointer = read_direct_pointer(fetch_direct());
  return {(static_cast<std::uint32_t>(dbr) << 16) | pointer, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_indirect_indexed(Access access) {
  const std::uint32_t base = (static_cast<std::uint32_t>(dbr) << 16) | read_direct_pointer(fetch_direct());
  index_penalty(base, y, access);
  return {(base + y) & 0xFFFFFF, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_long() {
  return {read_direct_long_pointer(), false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::direct_long_indexed() {
  return {(read_direct_long_pointer() + y) & 0xFFFFFF, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::absolute() {
  return {(static_cast<std::uint32_t>(dbr) << 16) | fetch16(), false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::absolute_indexed(std::uint16_t index, Access access) {
  const std::uint32_t base = (static_cast<std::uint32_t>(dbr) << 16) | fetch16();
  index_penalty(base, index, access);
  return {(base + index) & 0xFFFFFF, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::absolute_long(std::uint16_t index) {
  std::uint32_t address = fetch16();
  address |= static_cast<std::uint32_t>(fetch()) << 16;
  return {(address + index) & 0xFFFFFF, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::stack_relative() {
  const std::uint8_t offset = fetch();
  internal();
  return {static_cast<std::uint32_t>(s + offset) & 0xFFFF, true};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::stack_relative_indirect_indexed() {
  const Operand pointer_at = stack_relative();
  std::uint32_t pointer = read(pointer_at.address);
  pointer |= static_cast<std::uint32_t>(read(pointer_at.high())) << 8;
  internal();
  return {((static_cast<std::uint32_t>(dbr) << 16) + pointer + y) & 0xFFFFFF, false};
}

template <class Link>
typename W65816<Link>::Operand W65816<Link>::accumulator_operand(std::uint8_t opcode, Access access) {
  switch (opcode & 0x1F) {
  case 0x01: return direct_indexed_indirect();
  case 0x03: return stack_relative();
  case 0x05: return direct_operand();
  case 0x07: return direct_long();
  case 0x0D: return absolute();
  case 0x0F: return absolute_long(0);
  case 0x11: return direct_indirect_indexed(access);
  case 0x12: return direct_indirect();
  case 0x13: return stack_relative_indirect_indexed();
  case 0x15: return direct_indexed(x);
  case 0x17: return direct_long_indexed();
  case 0x19: return absolute_indexed(y, access);
  case 0x1D: return absolute_indexed(x, access);
  default: return absolute_long(x); // 0x1F
  }
}

// ---- data ----

template <class Link>
std::uint16_t W65816<Link>::load(const Operand& operand, bool narrow) {
  std::uint16_t value = read(operand.address);
  if (!narrow) {
    value = static_cast<std::uint16_t>(value | (read(operand.high()) << 8));
  }
  return value;
}

template <class Link>
void W65816<Link>::store(const Operand& operand, std::uint16_t value, bool narrow) {
  write(operand.address, static_cast<std::uint8_t>(value));
  if (!narrow) {
    write(operand.high(), static_cast<std::uint8_t>(value >> 8));
  }
}

template <class Link>
std::uint16_t W65816<Link>::immediate(bool narrow) {
  return narrow ? fetch() : fetch16();
}

template <class Link>
void W65816<Link>::set_flag(std::uint8_t flag, bool on) {
  p = static_cast<std::uint8_t>(on ? (p | flag) : (p & ~flag));
}

template <class Link>
void W65816<Link>::set_nz(std::uint16_t value, bool narrow) {
  const std::uint16_t mask = narrow ? 0x00FF : 0xFFFF;
  const std::uint16_t sign = narrow ? 0x0080 : 0x8000;
  set_flag(kZero, (value & mask) == 0);
  set_flag(kNegative, (value & sign) != 0);
}

template <class Link>
void W65816<Link>::set_a(std::uint16_t value) {
  a = memory8() ? static_cast<std::uint16_t>((a & 0xFF00) | (value & 0xFF)) : value;
  set_nz(value, memory8());
}

template <class Link>
void W65816<Link>::set_x(std::uint16_t value) {
  x = index8() ? static_cast<std::uint16_t>(value & 0xFF) : value;
  set_nz(value, index8());
}

template <class Link>
void W65816<Link>::set_y(std::uint16_t value) {
  y = index8() ? static_cast<std::uint16_t>(value & 0xFF) : value;
  set_nz(value, index8());
}

template <class Link>
std::uint16_t W65816<Link>::s_low_forced(std::uint16_t value) const {
  return e ? static_cast<std::uint16_t>(0x0100 | (value & 0xFF)) : value;
}

// ---- operations ----

template <class Link>
void W65816<Link>::add(std::uint16_t value) {
  if ((p & kDecimal) != 0) {
    add_decimal(value, false);
    return;
  }
  const bool narrow = memory8();
  const std::uint32_t mask = narrow ? 0xFF : 0xFFFF;
  const std::uint32_t sign = narrow ? 0x80 : 0x8000;
  const std::uint32_t left = a & mask;
  const std::uint32_t right = value & mask;
  const std::uint32_t sum = left + right + (p & kCarry);
  set_flag(kCarry, sum > mask);
  set_flag(kOverflow, (~(left ^ right) & (left ^ sum) & sign) != 0);
  set_a(static_cast<std::uint16_t>(sum));
}

template <class Link>
void W65816<Link>::subtract(std::uint16_t value) {
  const auto complement = static_cast<std::uint16_t>(~value);
  if ((p & kDecimal) != 0) {
    add_decimal(complement, true);
  } else {
    add(complement);
  }
}

// Decimal mode, digit by digit with the carry between them. A subtraction adds the ones' complement, and corrects the
// digits that gave no carry. V is the sign overflow before the top digit's correction; N, Z and C are the result's.
template <class Link>
void W65816<Link>::add_decimal(std::uint16_t value, bool subtracting) {
  const bool narrow = memory8();
  const int digits = narrow ? 2 : 4;
  const int sign = narrow ? 0x80 : 0x8000;
  const int left = narrow ? (a & 0xFF) : a;
  const int right = narrow ? (value & 0xFF) : value;
  int carry = p & kCarry;
  int result = 0;
  bool overflow = false;
  for (int digit = 0; digit < digits; ++digit) {
    const int shift = digit * 4;
    int sum = ((left >> shift) & 0x0F) + ((right >> shift) & 0x0F) + carry;
    if (digit == digits - 1) {
      const int uncorrected = result | (sum << shift);
      overflow = (~(left ^ right) & (left ^ uncorrected) & sign) != 0;
    }
    if (subtracting) {
      carry = sum > 0x0F ? 1 : 0;
      if (carry == 0) {
        sum -= 6;
      }
    } else {
      if (sum > 9) {
        sum += 6;
      }
      carry = sum > 0x0F ? 1 : 0;
    }
    result |= (sum & 0x0F) << shift;
  }
  set_flag(kCarry, carry != 0);
  set_flag(kOverflow, overflow);
  set_a(static_cast<std::uint16_t>(result));
}

template <class Link>
void W65816<Link>::compare(std::uint16_t reg, std::uint16_t value, bool narrow) {
  const std::uint16_t mask = narrow ? 0x00FF : 0xFFFF;
  const int difference = (reg & mask) - (value & mask);
  set_flag(kCarry, difference >= 0);
  set_nz(static_cast<std::uint16_t>(difference), narrow);
}

// BIT with a memory operand: N and V from its top bits, Z from the AND.
template <class Link>
void W65816<Link>::bit_test(std::uint16_t value) {
  const std::uint16_t mask = memory8() ? 0x00FF : 0xFFFF;
  set_flag(kNegative, (value & (memory8() ? 0x80 : 0x8000)) != 0);
  set_flag(kOverflow, (value & (memory8() ? 0x40 : 0x4000)) != 0);
  set_flag(kZero, (a & value & mask) == 0);
}

// The accumulator instructions, by the opcode's top three bits (STA is apart: it loads nothing).
template <class Link>
void W65816<Link>::accumulator_operation(std::uint8_t opcode, std::uint16_t value) {
  switch (opcode >> 5) {
  case 0: set_a(a | value); break;                                // ORA
  case 1: set_a(a & value); break;                                // AND
  case 2: set_a(a ^ value); break;                                // EOR
  case 3: add(value); break;                                      // ADC
  case 5: set_a(value); break;                                    // LDA
  case 6: compare(a, value, memory8()); break;                    // CMP
  default: subtract(value); break;                                // SBC
  }
}

// The read-modify-write operations: the shifts, INC and DEC by the opcode's top three bits, TSB and TRB by its low
// nibble.
template <class Link>
std::uint16_t W65816<Link>::modify(std::uint8_t opcode, std::uint16_t value) {
  const bool narrow = memory8();
  const std::uint16_t mask = narrow ? 0x00FF : 0xFFFF;
  const std::uint16_t sign = narrow ? 0x0080 : 0x8000;
  const int carry_in = p & kCarry;
  int result = 0;
  if ((opcode & 0x0F) == 0x04 || (opcode & 0x0F) == 0x0C) {
    set_flag(kZero, (a & value & mask) == 0);
    return static_cast<std::uint16_t>((opcode & 0x10) == 0 ? (value | a) : (value & ~a)); // TSB, TRB
  }
  switch (opcode >> 5) {
  case 0: // ASL
    set_flag(kCarry, (value & sign) != 0);
    result = value << 1;
    break;
  case 1: // ROL
    set_flag(kCarry, (value & sign) != 0);
    result = (value << 1) | carry_in;
    break;
  case 2: // LSR
    set_flag(kCarry, (value & 1) != 0);
    result = (value & mask) >> 1;
    break;
  case 3: // ROR
    set_flag(kCarry, (value & 1) != 0);
    result = ((value & mask) >> 1) | (carry_in != 0 ? sign : 0);
    break;
  case 6: // DEC
    result = value - 1;
    break;
  default: // INC
    result = value + 1;
    break;
  }
  set_nz(static_cast<std::uint16_t>(result), narrow);
  return static_cast<std::uint16_t>(result);
}

// Read, a cycle to modify, and the write, its high byte first. In emulation mode RWB is low on the middle cycle, as if
// writing the old value back like the 6502, but VDA is low too, so no memory takes it: it is an internal cycle.
template <class Link>
void W65816<Link>::read_modify_write(std::uint8_t opcode, const Operand& operand) {
  const bool narrow = memory8();
  memory_lock_ = true;
  const std::uint16_t value = load(operand, narrow);
  internal();
  const std::uint16_t result = modify(opcode, value);
  if (!narrow) {
    write(operand.high(), static_cast<std::uint8_t>(result >> 8));
  }
  write(operand.address, static_cast<std::uint8_t>(result));
  memory_lock_ = false;
}

// A branch taken costs a cycle, and in emulation mode another when it leaves the page.
template <class Link>
void W65816<Link>::branch(bool taken) {
  const auto offset = static_cast<std::int8_t>(fetch());
  if (!taken) {
    return;
  }
  const auto target = static_cast<std::uint16_t>(pc + offset);
  internal();
  if (e && ((target ^ pc) & 0xFF00) != 0) {
    internal();
  }
  pc = target;
}

// One byte of MVN (step 1) or MVP (step -1): the instruction runs again until C has counted down past zero.
template <class Link>
void W65816<Link>::block_move(int step) {
  dbr = fetch();
  const std::uint8_t source_bank = fetch();
  const std::uint8_t value = read((static_cast<std::uint32_t>(source_bank) << 16) | x);
  write((static_cast<std::uint32_t>(dbr) << 16) | y, value);
  internal();
  internal();
  const std::uint16_t mask = index8() ? 0x00FF : 0xFFFF;
  x = static_cast<std::uint16_t>((x + step) & mask);
  y = static_cast<std::uint16_t>((y + step) & mask);
  --a;
  if (a != 0xFFFF) {
    pc = static_cast<std::uint16_t>(pc - 3);
  }
}

// The interrupt sequences. BRK and COP arrive here with their signature byte fetched.
template <class Link>
void W65816<Link>::interrupt(Interrupt kind) {
  std::uint8_t pushed = p;
  switch (kind) {
  case Interrupt::Brk:
  case Interrupt::Cop: break;
  default:
    // The opcode at PC is fetched and thrown away, then a cycle passes.
    read(program_address(), W65816Read::Opcode);
    internal();
    if (e) {
      pushed = static_cast<std::uint8_t>(p & ~kIndex8); // B clear marks a hardware interrupt
    }
    break;
  }
  std::uint16_t vector = 0;
  switch (kind) {
  case Interrupt::Cop: vector = e ? 0xFFF4 : 0xFFE4; break;
  case Interrupt::Brk: vector = e ? 0xFFFE : 0xFFE6; break;
  case Interrupt::Abort: vector = e ? 0xFFF8 : 0xFFE8; break;
  case Interrupt::Nmi: vector = e ? 0xFFFA : 0xFFEA; break;
  case Interrupt::Irq: vector = e ? 0xFFFE : 0xFFEE; break;
  case Interrupt::Reset: vector = 0xFFFC; break;
  }
  if (kind == Interrupt::Reset) {
    // The pushes become reads: S drops by three.
    for (int i = 0; i < 3; ++i) {
      read(s);
      s = static_cast<std::uint16_t>(0x0100 | ((s - 1) & 0xFF));
    }
    set_e(true);
    d = 0;
    dbr = 0;
  } else {
    if (!e) {
      push8(pbr);
    }
    push8(static_cast<std::uint8_t>(pc >> 8));
    push8(static_cast<std::uint8_t>(pc));
    push8(pushed);
  }
  p = static_cast<std::uint8_t>((p | kIrqDisable) & ~kDecimal);
  pbr = 0;
  const std::uint8_t low = read(vector, W65816Read::Vector);
  pc = static_cast<std::uint16_t>(low | (read(static_cast<std::uint32_t>(vector) + 1, W65816Read::Vector) << 8));
}

template <class Link>
void W65816<Link>::execute() {
  instruction_address_ = program_address();
  if (reset_pending_) {
    start_clean();
    s = static_cast<std::uint16_t>(0x0100 | (s & 0xFF));
    interrupt(Interrupt::Reset);
    return;
  }
  if (stopped_) {
    internal(); // until RES
    return;
  }
  if (waiting_) {
    // WAI ends on an interrupt line, whether or not I lets the interrupt through.
    if (nmi_latch_ || irq_line_ || abort_latch_) {
      waiting_ = false;
    }
    internal();
    return;
  }
  if (abort_due_) {
    abort_due_ = false;
    interrupt(Interrupt::Abort);
    return;
  }
  if (interrupt_pending_) {
    if (nmi_latch_) {
      nmi_latch_ = false;
      interrupt(Interrupt::Nmi);
    } else {
      interrupt(Interrupt::Irq);
    }
    return;
  }

  const std::uint16_t old_a = a, old_x = x, old_y = y, old_s = s, old_d = d, old_pc = pc;
  const std::uint8_t old_pbr = pbr, old_dbr = dbr, old_p = p;
  const bool old_e = e;
  const std::uint8_t opcode = read(program_address(), W65816Read::Opcode);
  ++pc;
  run_opcode(opcode);
  if (abort_latch_) {
    a = old_a;
    x = old_x;
    y = old_y;
    s = old_s;
    d = old_d;
    pc = old_pc;
    pbr = old_pbr;
    dbr = old_dbr;
    p = old_p;
    e = old_e;
    abort_latch_ = false;
    abort_due_ = true;
    waiting_ = stopped_ = false;
  }
}

template <class Link>
void W65816<Link>::run_opcode(std::uint8_t opcode) {
  switch (opcode) {
  // ---- interrupts by software, and the waits ----
  case 0x00: // BRK
    fetch();
    interrupt(Interrupt::Brk);
    break;
  case 0x02: // COP
    fetch();
    interrupt(Interrupt::Cop);
    break;
  case 0x40: { // RTI
    internal_pc();
    internal_pc();
    const std::uint8_t status = pull8();
    // I is in force for the sampling at once, as on the 6502; the MX pin shows M and X unchanged to the end.
    set_flag(kIrqDisable, (status & kIrqDisable) != 0);
    pc = pull8();
    pc = static_cast<std::uint16_t>(pc | (pull8() << 8));
    if (!e) {
      pbr = pull8();
    }
    set_p(status);
    break;
  }
  case 0xCB: // WAI
    internal_pc();
    waiting_ = true;
    break;
  case 0xDB: // STP
    internal_pc();
    internal_pc();
    stopped_ = true;
    break;
  case 0x42: // WDM: reserved, two bytes that do nothing (the second isn't even read)
    internal_pc();
    ++pc;
    break;
  case 0xEA: // NOP
    internal_pc();
    break;

  // ---- jumps and calls ----
  case 0x4C: // JMP abs
    pc = fetch16();
    break;
  case 0x5C: { // JMP long
    const std::uint16_t target = fetch16();
    pbr = fetch();
    pc = target;
    break;
  }
  case 0x6C: { // JMP (abs): the pointer is in bank 0
    const std::uint16_t pointer = fetch16();
    const std::uint8_t low = read(pointer);
    pc = static_cast<std::uint16_t>(low | (read(static_cast<std::uint16_t>(pointer + 1)) << 8));
    break;
  }
  case 0xDC: { // JML [abs]
    const std::uint16_t pointer = fetch16();
    const std::uint8_t low = read(pointer);
    const std::uint8_t high = read(static_cast<std::uint16_t>(pointer + 1));
    pbr = read(static_cast<std::uint16_t>(pointer + 2));
    pc = static_cast<std::uint16_t>(low | (high << 8));
    break;
  }
  case 0x7C: { // JMP (abs,X): the pointer is in the program bank
    const auto pointer = static_cast<std::uint16_t>(fetch16() + x);
    internal();
    const std::uint32_t bank = static_cast<std::uint32_t>(pbr) << 16;
    const std::uint8_t low = read(bank | pointer);
    pc = static_cast<std::uint16_t>(low | (read(bank | static_cast<std::uint16_t>(pointer + 1)) << 8));
    break;
  }
  case 0xFC: { // JSR (abs,X)
    const std::uint8_t base_low = fetch();
    push8_long(static_cast<std::uint8_t>(pc >> 8));
    push8_long(static_cast<std::uint8_t>(pc));
    const auto pointer = static_cast<std::uint16_t>((base_low | (fetch() << 8)) + x);
    internal();
    const std::uint32_t bank = static_cast<std::uint32_t>(pbr) << 16;
    const std::uint8_t low = read(bank | pointer);
    pc = static_cast<std::uint16_t>(low | (read(bank | static_cast<std::uint16_t>(pointer + 1)) << 8));
    end_long_stack();
    break;
  }
  case 0x20: { // JSR abs
    const std::uint16_t target = fetch16();
    internal();
    --pc;
    push8(static_cast<std::uint8_t>(pc >> 8));
    push8(static_cast<std::uint8_t>(pc));
    pc = target;
    break;
  }
  case 0x22: { // JSL
    const std::uint16_t target = fetch16();
    push8_long(pbr);
    internal();
    const std::uint8_t bank = fetch();
    --pc;
    push8_long(static_cast<std::uint8_t>(pc >> 8));
    push8_long(static_cast<std::uint8_t>(pc));
    pbr = bank;
    pc = target;
    end_long_stack();
    break;
  }
  case 0x60: { // RTS
    internal_pc();
    internal_pc();
    const std::uint8_t low = pull8();
    pc = static_cast<std::uint16_t>(low | (pull8() << 8));
    internal();
    ++pc;
    break;
  }
  case 0x6B: { // RTL
    internal_pc();
    internal_pc();
    const std::uint8_t low = pull8_long();
    const std::uint8_t high = pull8_long();
    pbr = pull8_long();
    pc = static_cast<std::uint16_t>((low | (high << 8)) + 1);
    end_long_stack();
    break;
  }

  // ---- branches ----
  case 0x10: branch((p & kNegative) == 0); break; // BPL
  case 0x30: branch((p & kNegative) != 0); break; // BMI
  case 0x50: branch((p & kOverflow) == 0); break; // BVC
  case 0x70: branch((p & kOverflow) != 0); break; // BVS
  case 0x80: branch(true); break;                 // BRA
  case 0x90: branch((p & kCarry) == 0); break;    // BCC
  case 0xB0: branch((p & kCarry) != 0); break;    // BCS
  case 0xD0: branch((p & kZero) == 0); break;     // BNE
  case 0xF0: branch((p & kZero) != 0); break;     // BEQ
  case 0x82: {                                    // BRL
    const std::uint16_t offset = fetch16();
    internal();
    pc = static_cast<std::uint16_t>(pc + offset);
    break;
  }

  // ---- flags ----
  case 0x18: internal_pc(); set_flag(kCarry, false); break;      // CLC
  case 0x38: internal_pc(); set_flag(kCarry, true); break;       // SEC
  case 0x58: internal_pc(); set_flag(kIrqDisable, false); break; // CLI
  case 0x78: internal_pc(); set_flag(kIrqDisable, true); break;  // SEI
  case 0xB8: internal_pc(); set_flag(kOverflow, false); break;   // CLV
  case 0xD8: internal_pc(); set_flag(kDecimal, false); break;    // CLD
  case 0xF8: internal_pc(); set_flag(kDecimal, true); break;     // SED
  case 0xC2: {                                                   // REP
    const std::uint8_t mask = fetch();
    internal();
    set_p(static_cast<std::uint8_t>(p & ~mask));
    break;
  }
  case 0xE2: { // SEP
    const std::uint8_t mask = fetch();
    internal();
    set_p(static_cast<std::uint8_t>(p | mask));
    break;
  }
  case 0xFB: { // XCE: C and E change places
    internal_pc();
    const bool carry = (p & kCarry) != 0;
    set_flag(kCarry, e);
    set_e(carry);
    break;
  }

  // ---- register to register ----
  case 0xAA: internal_pc(); set_x(a); break;                    // TAX
  case 0xA8: internal_pc(); set_y(a); break;                    // TAY
  case 0x8A: internal_pc(); set_a(x); break;                    // TXA
  case 0x98: internal_pc(); set_a(y); break;                    // TYA
  case 0x9B: internal_pc(); set_y(x); break;                    // TXY
  case 0xBB: internal_pc(); set_x(y); break;                    // TYX
  case 0xBA: internal_pc(); set_x(s); break;                    // TSX
  case 0x9A: internal_pc(); s = s_low_forced(x); break;         // TXS
  case 0x1B: internal_pc(); s = s_low_forced(a); break;         // TCS
  case 0x3B: internal_pc(); a = s; set_nz(a, false); break;     // TSC
  case 0x5B: internal_pc(); d = a; set_nz(d, false); break;     // TCD
  case 0x7B: internal_pc(); a = d; set_nz(a, false); break;     // TDC
  case 0xEB:                                                    // XBA
    internal_pc();
    internal_pc();
    a = static_cast<std::uint16_t>((a << 8) | (a >> 8));
    set_nz(a, true);
    break;
  case 0xE8: internal_pc(); set_x(static_cast<std::uint16_t>(x + 1)); break; // INX
  case 0xC8: internal_pc(); set_y(static_cast<std::uint16_t>(y + 1)); break; // INY
  case 0xCA: internal_pc(); set_x(static_cast<std::uint16_t>(x - 1)); break; // DEX
  case 0x88: internal_pc(); set_y(static_cast<std::uint16_t>(y - 1)); break; // DEY

  // ---- the stack ----
  case 0x48: push_register(a, !memory8()); break;                 // PHA
  case 0xDA: push_register(x, !index8()); break;                  // PHX
  case 0x5A: push_register(y, !index8()); break;                  // PHY
  case 0x08: push_register(p, false); break;                      // PHP
  case 0x68: set_a(pull_register(!memory8())); break;             // PLA
  case 0xFA: set_x(pull_register(!index8())); break;              // PLX
  case 0x7A: set_y(pull_register(!index8())); break;              // PLY
  case 0x28: set_p(static_cast<std::uint8_t>(pull_register(false))); break; // PLP
  case 0x8B: push_register(dbr, false); break;                    // PHB
  case 0x4B: push_register(pbr, false); break;                    // PHK
  case 0xAB:                                                      // PLB
    internal_pc();
    internal_pc();
    dbr = pull8_long();
    set_nz(dbr, true);
    end_long_stack();
    break;
  case 0x0B: // PHD
    internal_pc();
    push8_long(static_cast<std::uint8_t>(d >> 8));
    push8_long(static_cast<std::uint8_t>(d));
    end_long_stack();
    break;
  case 0x2B: { // PLD
    internal_pc();
    internal_pc();
    const std::uint8_t low = pull8_long();
    d = static_cast<std::uint16_t>(low | (pull8_long() << 8));
    set_nz(d, false);
    end_long_stack();
    break;
  }
  case 0xF4: { // PEA
    const std::uint16_t value = fetch16();
    push8_long(static_cast<std::uint8_t>(value >> 8));
    push8_long(static_cast<std::uint8_t>(value));
    end_long_stack();
    break;
  }
  case 0xD4: { // PEI (dp)
    const auto address = static_cast<std::uint16_t>(d + fetch_direct());
    const std::uint8_t low = read(address);
    const std::uint8_t high = read(static_cast<std::uint16_t>(address + 1));
    push8_long(high);
    push8_long(low);
    end_long_stack();
    break;
  }
  case 0x62: { // PER
    const std::uint16_t offset = fetch16();
    internal();
    const auto value = static_cast<std::uint16_t>(pc + offset);
    push8_long(static_cast<std::uint8_t>(value >> 8));
    push8_long(static_cast<std::uint8_t>(value));
    end_long_stack();
    break;
  }

  // ---- block moves ----
  case 0x54: block_move(1); break;  // MVN
  case 0x44: block_move(-1); break; // MVP

  // ---- the index registers' loads, stores and compares ----
  case 0xA2: set_x(immediate(index8())); break;                                  // LDX
  case 0xA6: set_x(load(direct_operand(), index8())); break;
  case 0xAE: set_x(load(absolute(), index8())); break;
  case 0xB6: set_x(load(direct_indexed(y), index8())); break;
  case 0xBE: set_x(load(absolute_indexed(y, Access::Read), index8())); break;
  case 0xA0: set_y(immediate(index8())); break;                                  // LDY
  case 0xA4: set_y(load(direct_operand(), index8())); break;
  case 0xAC: set_y(load(absolute(), index8())); break;
  case 0xB4: set_y(load(direct_indexed(x), index8())); break;
  case 0xBC: set_y(load(absolute_indexed(x, Access::Read), index8())); break;
  case 0x86: store(direct_operand(), x, index8()); break;                        // STX
  case 0x8E: store(absolute(), x, index8()); break;
  case 0x96: store(direct_indexed(y), x, index8()); break;
  case 0x84: store(direct_operand(), y, index8()); break;                        // STY
  case 0x8C: store(absolute(), y, index8()); break;
  case 0x94: store(direct_indexed(x), y, index8()); break;
  case 0xE0: compare(x, immediate(index8()), index8()); break;                   // CPX
  case 0xE4: compare(x, load(direct_operand(), index8()), index8()); break;
  case 0xEC: compare(x, load(absolute(), index8()), index8()); break;
  case 0xC0: compare(y, immediate(index8()), index8()); break;                   // CPY
  case 0xC4: compare(y, load(direct_operand(), index8()), index8()); break;
  case 0xCC: compare(y, load(absolute(), index8()), index8()); break;

  // ---- STZ and BIT ----
  case 0x64: store(direct_operand(), 0, memory8()); break; // STZ
  case 0x74: store(direct_indexed(x), 0, memory8()); break;
  case 0x9C: store(absolute(), 0, memory8()); break;
  case 0x9E: store(absolute_indexed(x, Access::Write), 0, memory8()); break;
  case 0x24: bit_test(load(direct_operand(), memory8())); break; // BIT
  case 0x2C: bit_test(load(absolute(), memory8())); break;
  case 0x34: bit_test(load(direct_indexed(x), memory8())); break;
  case 0x3C: bit_test(load(absolute_indexed(x, Access::Read), memory8())); break;
  case 0x89: { // BIT #: only Z changes
    const std::uint16_t value = immediate(memory8());
    set_flag(kZero, (a & value & (memory8() ? 0x00FF : 0xFFFF)) == 0);
    break;
  }

  // ---- read-modify-write ----
  case 0x0A: // ASL A
  case 0x2A: // ROL A
  case 0x4A: // LSR A
  case 0x6A: // ROR A
    internal_pc();
    set_a(modify(opcode, a));
    break;
  case 0x1A: internal_pc(); set_a(static_cast<std::uint16_t>(a + 1)); break; // INC A
  case 0x3A: internal_pc(); set_a(static_cast<std::uint16_t>(a - 1)); break; // DEC A
  case 0x04: // TSB dp
  case 0x14: // TRB dp
  case 0x06: // ASL dp
  case 0x26: // ROL dp
  case 0x46: // LSR dp
  case 0x66: // ROR dp
  case 0xC6: // DEC dp
  case 0xE6: // INC dp
    read_modify_write(opcode, direct_operand());
    break;
  case 0x0C: // TSB abs
  case 0x1C: // TRB abs
  case 0x0E: // ASL abs
  case 0x2E: // ROL abs
  case 0x4E: // LSR abs
  case 0x6E: // ROR abs
  case 0xCE: // DEC abs
  case 0xEE: // INC abs
    read_modify_write(opcode, absolute());
    break;
  case 0x16: // ASL dp,X
  case 0x36: // ROL dp,X
  case 0x56: // LSR dp,X
  case 0x76: // ROR dp,X
  case 0xD6: // DEC dp,X
  case 0xF6: // INC dp,X
    read_modify_write(opcode, direct_indexed(x));
    break;
  case 0x1E: // ASL abs,X
  case 0x3E: // ROL abs,X
  case 0x5E: // LSR abs,X
  case 0x7E: // ROR abs,X
  case 0xDE: // DEC abs,X
  case 0xFE: // INC abs,X
    read_modify_write(opcode, absolute_indexed(x, Access::Write));
    break;

  // ---- the accumulator instructions: ORA, AND, EOR, ADC, STA, LDA, CMP and SBC, in fifteen modes ----
  default:
    if ((opcode & 0x1F) == 0x09) {
      accumulator_operation(opcode, immediate(memory8()));
    } else if ((opcode >> 5) == 4) {
      store(accumulator_operand(opcode, Access::Write), a, memory8()); // STA
    } else {
      accumulator_operation(opcode, load(accumulator_operand(opcode, Access::Read), memory8()));
    }
    break;
  }
}

template <class Link>
void W65816<Link>::sync_state(emu::StateArchive& archive) {
  archive.section("W65816", 1, [&] {
    archive.sync("C", a);
    archive.sync("X", x);
    archive.sync("Y", y);
    archive.sync("S", s);
    archive.sync("D", d);
    archive.sync("PC", pc);
    archive.sync("PBR", pbr);
    archive.sync("DBR", dbr);
    archive.sync("P", p);
    archive.sync("E", e);
    archive.sync("Cycles", cycles);
    archive.sync("BusAddress", bus_address_);
    archive.sync("InstructionAddress", instruction_address_);
    archive.sync("IrqLine", irq_line_);
    archive.sync("NmiLine", nmi_line_);
    archive.sync("NmiLatch", nmi_latch_);
    archive.sync("AbortLatch", abort_latch_);
    archive.sync("AbortDue", abort_due_);
    archive.sync("ResetPending", reset_pending_);
    archive.sync("InterruptPending", interrupt_pending_);
    archive.sync("Waiting", waiting_);
    archive.sync("Stopped", stopped_);
  });
}

} // namespace vitrine::devices
