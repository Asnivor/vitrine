// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Part of arm7tdmi.h.

#include <bit>
#include <utility>

namespace vitrine::devices {

template <class Link>
void Arm7Tdmi<Link>::reset() {
  change_bank(kSupervisorMode);
  cpsr_ = kSupervisorMode | kIrqDisable | kFiqDisable;
  aborted_ = false;
  refill(0);
}

template <class Link>
bool Arm7Tdmi<Link>::accept() {
  if (fiq_ && (cpsr_ & kFiqDisable) == 0) {
    enter(0x1C, kFiqMode, pc() + 4);
    cpsr_ |= kFiqDisable;
    return true;
  }
  if (irq_ && (cpsr_ & kIrqDisable) == 0) {
    enter(0x18, kIrqMode, pc() + 4);
    return true;
  }
  return false;
}

template <class Link>
void Arm7Tdmi<Link>::execute() {
  const Fetched now = pipe_[0];
  pipe_[0] = pipe_[1];
  pipe_[1] = fetch(r_[kPc], std::exchange(sequential_, true));
  flushed_ = false;
  if (now.aborted) {
    enter(0x0C, kAbortMode, pc() + 4);
    return;
  }
  if (thumb()) {
    thumb_instruction(now.word);
  } else if (passes(now.word >> 28)) {
    arm(now.word);
  }
  if (!flushed_) {
    r_[kPc] += size();
  }
}

// ---- the flags ----

template <class Link>
bool Arm7Tdmi<Link>::passes(std::uint32_t condition) const {
  const bool n = (cpsr_ & kNegative) != 0;
  const bool z = (cpsr_ & kZero) != 0;
  const bool c = (cpsr_ & kCarry) != 0;
  const bool v = (cpsr_ & kOverflow) != 0;
  bool yes = false;
  switch (condition >> 1) {
  case 0:
    yes = z;
    break;
  case 1:
    yes = c;
    break;
  case 2:
    yes = n;
    break;
  case 3:
    yes = v;
    break;
  case 4:
    yes = c && !z;
    break;
  case 5:
    yes = n == v;
    break;
  case 6:
    yes = n == v && !z;
    break;
  default:
    return (condition & 1) == 0; // always, and never
  }
  return yes != ((condition & 1) != 0);
}

template <class Link>
std::uint32_t Arm7Tdmi<Link>::add(std::uint32_t a, std::uint32_t b, std::uint32_t carry, bool set) {
  const std::uint64_t sum = std::uint64_t{a} + b + carry;
  const auto value = static_cast<std::uint32_t>(sum);
  if (set) {
    set_logical(value, (sum >> 32) != 0);
    cpsr_ = (cpsr_ & ~kOverflow) | (((a ^ value) & (b ^ value)) >> 31 != 0 ? kOverflow : 0);
  }
  return value;
}

// ---- the pipeline ----

template <class Link>
typename Arm7Tdmi<Link>::Fetched Arm7Tdmi<Link>::fetch(std::uint32_t address, bool sequential) {
  const std::uint32_t word = link_.arm7_fetch(address, thumb(), sequential);
  return {word, std::exchange(aborted_, false)};
}

template <class Link>
void Arm7Tdmi<Link>::refill(std::uint32_t address) {
  address &= ~(size() - 1);
  pipe_[0] = fetch(address, false);
  pipe_[1] = fetch(address + size(), true);
  r_[kPc] = address + 2 * size();
  sequential_ = true;
}

template <class Link>
void Arm7Tdmi<Link>::branch(std::uint32_t address) {
  refill(address);
  flushed_ = true;
}

template <class Link>
void Arm7Tdmi<Link>::write_status(std::uint32_t value) {
  change_bank(value);
  cpsr_ = value | 0x10; // the chip has no modes of 26 bits
}

template <class Link>
void Arm7Tdmi<Link>::restore_status() {
  const unsigned bank = bank_of(cpsr_);
  if (bank != 0) {
    write_status(spsr_[bank]);
  }
}

template <class Link>
void Arm7Tdmi<Link>::enter(std::uint32_t vector, std::uint32_t mode, std::uint32_t link) {
  const std::uint32_t old = cpsr_;
  change_bank(mode);
  cpsr_ = (cpsr_ & ~(kMode | kThumb)) | mode | kIrqDisable;
  spsr_[bank_of(mode)] = old;
  r_[kLink] = link;
  branch(vector);
}

template <class Link>
void Arm7Tdmi<Link>::set_register(unsigned index, std::uint32_t value) {
  if (index == kPc) {
    refill(value);
  } else {
    r_[index] = value;
  }
}

template <class Link>
void Arm7Tdmi<Link>::set_cpsr(std::uint32_t value) {
  const std::uint32_t at = pc();
  const bool other = ((value ^ cpsr_) & kThumb) != 0;
  write_status(value);
  if (other) {
    refill(at);
  }
}

// ---- data ----

// A word or halfword from an odd place comes turned round, and a signed halfword as its one byte.
template <class Link>
std::uint32_t Arm7Tdmi<Link>::load(std::uint32_t address, unsigned bytes, bool is_signed) {
  sequential_ = false;
  if (bytes == 1 || (bytes == 2 && is_signed && (address & 1) != 0)) {
    const std::uint32_t value = bytes == 1 ? link_.arm7_read(address, 1, false) & 0xFF
                                           : link_.arm7_read(address & ~1U, 2, false) >> 8 & 0xFF;
    return is_signed ? static_cast<std::uint32_t>(static_cast<std::int8_t>(value)) : value;
  }
  if (bytes == 2) {
    const std::uint32_t value = link_.arm7_read(address & ~1U, 2, false) & 0xFFFF;
    return is_signed ? static_cast<std::uint32_t>(static_cast<std::int16_t>(value)) : std::rotr(value, (address & 1) * 8);
  }
  return std::rotr(link_.arm7_read(address & ~3U, 4, false), static_cast<int>(address & 3) * 8);
}

template <class Link>
void Arm7Tdmi<Link>::store(std::uint32_t address, std::uint32_t value, unsigned bytes) {
  sequential_ = false;
  const std::uint32_t mask = bytes == 4 ? 0xFFFFFFFF : (1U << (bytes * 8)) - 1;
  link_.arm7_write(address & ~(bytes - 1), value & mask, bytes, false);
}

template <class Link>
void Arm7Tdmi<Link>::load_register(unsigned index, std::uint32_t value) {
  link_.arm7_idle(1);
  if (index == kPc) {
    branch(value);
  } else {
    r_[index] = value;
  }
}

template <class Link>
bool Arm7Tdmi<Link>::data_abort() {
  if (!aborted_) {
    return false;
  }
  aborted_ = false;
  link_.arm7_idle(1);
  enter(0x10, kAbortMode, pc() + 8);
  return true;
}

// A cycle for each byte of the factor that isn't all sign.
template <class Link>
void Arm7Tdmi<Link>::multiply_time(std::uint32_t factor, bool is_signed) {
  int cycles = 1;
  for (std::uint32_t mask = 0xFFFFFF00; mask != 0; mask <<= 8) {
    const std::uint32_t rest = factor & mask;
    if (rest == 0 || (is_signed && rest == mask)) {
      break;
    }
    ++cycles;
  }
  link_.arm7_idle(cycles);
}

// ---- ARM ----

template <class Link>
void Arm7Tdmi<Link>::arm(std::uint32_t op) {
  switch (op >> 25 & 7) {
  case 0:
    if ((op & 0x0FFFFFF0) == 0x012FFF10) { // BX
      const std::uint32_t to = r_[op & 15];
      cpsr_ = (cpsr_ & ~kThumb) | ((to & 1) != 0 ? kThumb : 0);
      branch(to);
    } else if ((op & 0x90) == 0x90) {
      if ((op & 0x60) != 0) {
        halfword(op);
      } else if ((op & 0x01000000) != 0) {
        swap(op);
      } else {
        multiply(op);
      }
    } else if ((op & 0x01900000) == 0x01000000) {
      status_transfer(op);
    } else {
      data_processing(op);
    }
    break;
  case 1:
    if ((op & 0x01900000) == 0x01000000) {
      status_transfer(op);
    } else {
      data_processing(op);
    }
    break;
  case 2:
    single(op);
    break;
  case 3:
    if ((op & 0x10) != 0) {
      link_.arm7_idle(1);
      enter(0x04, kUndefinedMode, pc() + 4);
    } else {
      single(op);
    }
    break;
  case 4:
    multiple(op);
    break;
  case 5: {
    const std::uint32_t from = r_[kPc];
    const auto distance = static_cast<std::uint32_t>(static_cast<std::int32_t>(op << 8) >> 6);
    if ((op & 0x01000000) != 0) {
      r_[kLink] = from - 4;
    }
    branch(from + distance);
    break;
  }
  case 6: // no coprocessor answers
    link_.arm7_idle(1);
    enter(0x04, kUndefinedMode, pc() + 4);
    break;
  default:
    if ((op & 0x01000000) != 0) {
      enter(0x08, kSupervisorMode, pc() + 4);
    } else {
      link_.arm7_idle(1);
      enter(0x04, kUndefinedMode, pc() + 4);
    }
    break;
  }
}

// `amount` is from a register: up to 255, and nought does nothing.
template <class Link>
typename Arm7Tdmi<Link>::Operand Arm7Tdmi<Link>::shift(unsigned kind, std::uint32_t value, unsigned amount) const {
  if (amount == 0) {
    return {value, carry()};
  }
  switch (kind) {
  case 0: // LSL
    if (amount < 32) {
      return {value << amount, (value >> (32 - amount) & 1) != 0};
    }
    return {0, amount == 32 && (value & 1) != 0};
  case 1: // LSR
    if (amount < 32) {
      return {value >> amount, (value >> (amount - 1) & 1) != 0};
    }
    return {0, amount == 32 && value >> 31 != 0};
  case 2: { // ASR
    const auto number = static_cast<std::int32_t>(value);
    if (amount < 32) {
      return {static_cast<std::uint32_t>(number >> amount), (value >> (amount - 1) & 1) != 0};
    }
    return {static_cast<std::uint32_t>(number >> 31), value >> 31 != 0};
  }
  default: { // ROR
    const std::uint32_t turned = std::rotr(value, static_cast<int>(amount & 31));
    return {turned, turned >> 31 != 0};
  }
  }
}

template <class Link>
typename Arm7Tdmi<Link>::Operand Arm7Tdmi<Link>::shifted(std::uint32_t op) {
  const unsigned kind = op >> 5 & 3;
  if ((op & 0x10) != 0) { // by a register; R15 is a word further by then
    link_.arm7_idle(1);
    const unsigned amount = r_[op >> 8 & 15] & 0xFF;
    const std::uint32_t value = r_[op & 15] + ((op & 15) == kPc ? 4 : 0);
    return shift(kind, value, amount);
  }
  const std::uint32_t value = r_[op & 15];
  const unsigned amount = op >> 7 & 31;
  if (amount == 0) {
    if (kind == 0) {
      return {value, carry()};
    }
    if (kind == 3) { // RRX
      return {value >> 1 | (carry() ? 0x80000000 : 0), (value & 1) != 0};
    }
    return shift(kind, value, 32);
  }
  return shift(kind, value, amount);
}

template <class Link>
void Arm7Tdmi<Link>::data_processing(std::uint32_t op) {
  const bool set = (op & 1U << 20) != 0;
  Operand second{};
  std::uint32_t first = 0;
  if ((op & 1U << 25) != 0) {
    const int turn = static_cast<int>(op >> 8 & 15) * 2;
    second.value = std::rotr(op & 0xFF, turn);
    second.carry = turn == 0 ? carry() : second.value >> 31 != 0;
    first = r_[op >> 16 & 15];
  } else {
    second = shifted(op);
    first = r_[op >> 16 & 15] + ((op >> 16 & 15) == kPc && (op & 0x10) != 0 ? 4 : 0);
  }
  const unsigned to = op >> 12 & 15;
  const std::uint32_t with_carry = carry() ? 1 : 0;
  std::uint32_t value = 0;
  bool logical = false;
  bool keep = true;
  switch (op >> 21 & 15) {
  case 0x8: // TST
    keep = false;
    [[fallthrough]];
  case 0x0: // AND
    value = first & second.value;
    logical = true;
    break;
  case 0x9: // TEQ
    keep = false;
    [[fallthrough]];
  case 0x1: // EOR
    value = first ^ second.value;
    logical = true;
    break;
  case 0xA: // CMP
    keep = false;
    [[fallthrough]];
  case 0x2: // SUB
    value = subtract(first, second.value, 1, set);
    break;
  case 0x3: // RSB
    value = subtract(second.value, first, 1, set);
    break;
  case 0xB: // CMN
    keep = false;
    [[fallthrough]];
  case 0x4: // ADD
    value = add(first, second.value, 0, set);
    break;
  case 0x5: // ADC
    value = add(first, second.value, with_carry, set);
    break;
  case 0x6: // SBC
    value = subtract(first, second.value, with_carry, set);
    break;
  case 0x7: // RSC
    value = subtract(second.value, first, with_carry, set);
    break;
  case 0xC: // ORR
    value = first | second.value;
    logical = true;
    break;
  case 0xD: // MOV
    value = second.value;
    logical = true;
    break;
  case 0xE: // BIC
    value = first & ~second.value;
    logical = true;
    break;
  default: // MVN
    value = ~second.value;
    logical = true;
    break;
  }
  if (logical && set) {
    set_logical(value, second.carry);
  }
  if (to == kPc && set) { // back from an exception
    restore_status();
  }
  if (!keep) {
    return;
  }
  if (to == kPc) {
    branch(value);
  } else {
    r_[to] = value;
  }
}

template <class Link>
void Arm7Tdmi<Link>::status_transfer(std::uint32_t op) {
  const bool saved = (op & 1U << 22) != 0;
  const unsigned bank = bank_of(cpsr_);
  if ((op & 1U << 21) == 0) { // MRS
    r_[op >> 12 & 15] = saved && bank != 0 ? spsr_[bank] : cpsr_;
    return;
  }
  const std::uint32_t value =
      (op & 1U << 25) != 0 ? std::rotr(op & 0xFF, static_cast<int>(op >> 8 & 15) * 2) : r_[op & 15];
  std::uint32_t mask = 0;
  for (unsigned field = 0; field < 4; ++field) {
    mask |= (op & 1U << (16 + field)) != 0 ? 0xFFU << (field * 8) : 0;
  }
  if (saved) {
    if (bank != 0) {
      spsr_[bank] = (spsr_[bank] & ~mask) | (value & mask);
    }
    return;
  }
  if ((cpsr_ & kMode) == kUserMode) {
    mask &= 0xFF000000;
  }
  mask &= ~kThumb; // only BX and an exception's end change the state
  write_status((cpsr_ & ~mask) | (value & mask));
}

template <class Link>
void Arm7Tdmi<Link>::multiply(std::uint32_t op) {
  const std::uint32_t factor = r_[op >> 8 & 15];
  const std::uint32_t other = r_[op & 15];
  const unsigned to = op >> 16 & 15;
  const unsigned extra = op >> 12 & 15;
  const bool accumulate = (op & 1U << 21) != 0;
  const bool set = (op & 1U << 20) != 0;
  if ((op & 1U << 23) == 0) {
    multiply_time(factor, true);
    if (accumulate) {
      link_.arm7_idle(1);
    }
    const std::uint32_t value = other * factor + (accumulate ? r_[extra] : 0);
    if (to != kPc) {
      r_[to] = value;
    }
    if (set) {
      set_nz(value);
    }
    return;
  }
  const bool is_signed = (op & 1U << 22) != 0;
  multiply_time(factor, is_signed);
  link_.arm7_idle(accumulate ? 2 : 1);
  std::uint64_t value = is_signed ? static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(other)} *
                                                               static_cast<std::int32_t>(factor))
                                  : std::uint64_t{other} * factor;
  if (accumulate) {
    value += std::uint64_t{r_[to]} << 32 | r_[extra];
  }
  r_[extra] = static_cast<std::uint32_t>(value);
  r_[to] = static_cast<std::uint32_t>(value >> 32);
  if (set) {
    set_nz(r_[to]);
    if (value != 0) {
      cpsr_ &= ~kZero;
    }
  }
}

template <class Link>
void Arm7Tdmi<Link>::swap(std::uint32_t op) {
  const std::uint32_t address = r_[op >> 16 & 15];
  const unsigned bytes = (op & 1U << 22) != 0 ? 1 : 4;
  const std::uint32_t value = load(address, bytes, false);
  if (data_abort()) {
    return;
  }
  store(address, r_[op & 15], bytes);
  if (data_abort()) {
    return;
  }
  load_register(op >> 12 & 15, value);
}

template <class Link>
void Arm7Tdmi<Link>::single(std::uint32_t op) {
  const unsigned base = op >> 16 & 15;
  const unsigned data = op >> 12 & 15;
  const std::uint32_t offset = (op & 1U << 25) != 0 ? shifted(op & ~0x10U).value : op & 0xFFF;
  const std::uint32_t from = r_[base];
  const std::uint32_t moved = (op & 1U << 23) != 0 ? from + offset : from - offset;
  const bool before = (op & 1U << 24) != 0;
  const unsigned bytes = (op & 1U << 22) != 0 ? 1 : 4;
  const bool writes_back = (!before || (op & 1U << 21) != 0) && base != kPc;
  const std::uint32_t address = before ? moved : from;
  if ((op & 1U << 20) != 0) {
    const std::uint32_t value = load(address, bytes, false);
    if (writes_back) {
      r_[base] = moved;
    }
    if (!data_abort()) {
      load_register(data, value);
    }
    return;
  }
  store(address, r_[data] + (data == kPc ? 4 : 0), bytes);
  if (writes_back) {
    r_[base] = moved;
  }
  data_abort();
}

template <class Link>
void Arm7Tdmi<Link>::halfword(std::uint32_t op) {
  const unsigned base = op >> 16 & 15;
  const unsigned data = op >> 12 & 15;
  const std::uint32_t offset = (op & 1U << 22) != 0 ? (op >> 4 & 0xF0) | (op & 0x0F) : r_[op & 15];
  const std::uint32_t from = r_[base];
  const std::uint32_t moved = (op & 1U << 23) != 0 ? from + offset : from - offset;
  const bool before = (op & 1U << 24) != 0;
  const bool writes_back = (!before || (op & 1U << 21) != 0) && base != kPc;
  const std::uint32_t address = before ? moved : from;
  if ((op & 1U << 20) != 0) {
    const bool is_signed = (op & 0x40) != 0;
    const std::uint32_t value = load(address, (op & 0x20) != 0 ? 2 : 1, is_signed);
    if (writes_back) {
      r_[base] = moved;
    }
    if (!data_abort()) {
      load_register(data, value);
    }
    return;
  }
  store(address, r_[data] + (data == kPc ? 4 : 0), 2);
  if (writes_back) {
    r_[base] = moved;
  }
  data_abort();
}

template <class Link>
void Arm7Tdmi<Link>::multiple(std::uint32_t op) {
  transfer(op & 0xFFFF, op >> 16 & 15, op);
}

// LDM and STM; `op` has the bits of the ARM instruction, whoever asks. An empty list moves R15 and the base by 16 words.
template <class Link>
void Arm7Tdmi<Link>::transfer(std::uint32_t list, unsigned base, std::uint32_t op) {
  constexpr std::uint32_t kPcBit = 1U << kPc;
  const bool loads = (op & 1U << 20) != 0;
  const bool writes_back = (op & 1U << 21) != 0;
  const bool other_bank = (op & 1U << 22) != 0;
  const bool up = (op & 1U << 23) != 0;
  const bool before = (op & 1U << 24) != 0;
  const std::uint32_t from = r_[base];
  const std::uint32_t length = list == 0 ? 0x40 : static_cast<std::uint32_t>(std::popcount(list)) * 4;
  const std::uint32_t moved = up ? from + length : from - length;
  std::uint32_t address = (up ? from : moved) + (before == up ? 4 : 0);
  if (list == 0) {
    list = kPcBit;
  }
  const bool restores = other_bank && loads && (list & kPcBit) != 0;
  const bool user = other_bank && !restores;
  const std::uint32_t ahead = thumb() ? 2 : 4;

  bool first = true;
  bool refused = false;
  std::uint32_t target = 0;
  sequential_ = false;
  for (unsigned index = 0; index < 16; ++index) {
    if ((list & 1U << index) == 0) {
      continue;
    }
    if (loads) {
      const std::uint32_t value = link_.arm7_read(address & ~3U, 4, !first);
      if (first && writes_back) { // a loaded base wins over it
        r_[base] = moved;
      }
      refused = refused || aborted_;
      if (!refused) { // what comes after a refused word stays as it was
        if (index == kPc) {
          target = value;
        } else {
          (user ? user_reg(index) : r_[index]) = value;
        }
      }
    } else {
      const std::uint32_t value = index == kPc ? r_[kPc] + ahead : user ? user_reg(index) : r_[index];
      link_.arm7_write(address & ~3U, value, 4, !first);
      if (first && writes_back) { // the first register is stored before the base changes
        r_[base] = moved;
      }
    }
    first = false;
    address += 4;
  }
  if (aborted_) {
    if (loads && base != kPc) {
      r_[base] = writes_back ? moved : from;
    }
    data_abort();
    return;
  }
  if (!loads) {
    return;
  }
  link_.arm7_idle(1);
  if ((list & kPcBit) != 0) {
    if (restores) {
      restore_status();
    }
    branch(target);
  }
}

// ---- Thumb ----

template <class Link>
void Arm7Tdmi<Link>::thumb_instruction(std::uint32_t op) {
  switch (op >> 13) {
  case 0:
    thumb_shift(op);
    break;
  case 1:
    thumb_immediate(op);
    break;
  case 2:
    if ((op & 0x1000) != 0 || (op & 0x0800) != 0) {
      thumb_memory(op);
    } else if ((op & 0x0400) != 0) {
      thumb_high(op);
    } else {
      thumb_alu(op);
    }
    break;
  case 3:
  case 4:
    thumb_memory(op);
    break;
  case 5:
    if ((op & 0x1000) == 0) { // an address from R15 or the stack pointer
      const std::uint32_t offset = (op & 0xFF) * 4;
      r_[op >> 8 & 7] = ((op & 0x0800) != 0 ? r_[kStack] : r_[kPc] & ~3U) + offset;
    } else if ((op & 0x0F00) == 0) {
      const std::uint32_t offset = (op & 0x7F) * 4;
      r_[kStack] += (op & 0x80) != 0 ? 0 - offset : offset;
    } else if ((op & 0x0600) == 0x0400) { // PUSH and POP
      const bool loads = (op & 0x0800) != 0;
      const std::uint32_t list = (op & 0xFF) | ((op & 0x0100) == 0 ? 0 : loads ? 1U << kPc : 1U << kLink);
      transfer(list, kStack, loads ? 0x00B00000 : 0x01200000); // LDMIA and STMDB, with write-back
    } else {
      link_.arm7_idle(1);
      enter(0x04, kUndefinedMode, pc() + 2);
    }
    break;
  default:
    thumb_flow(op);
    break;
  }
}

template <class Link>
void Arm7Tdmi<Link>::thumb_shift(std::uint32_t op) {
  const std::uint32_t source = r_[op >> 3 & 7];
  std::uint32_t& to = r_[op & 7];
  const unsigned kind = op >> 11 & 3;
  if (kind == 3) { // three operands
    const unsigned field = op >> 6 & 7;
    const std::uint32_t second = (op & 0x0400) != 0 ? field : r_[field];
    to = (op & 0x0200) != 0 ? subtract(source, second, 1, true) : add(source, second, 0, true);
    return;
  }
  const unsigned amount = op >> 6 & 31;
  const Operand result = shift(kind, source, amount == 0 && kind != 0 ? 32 : amount);
  to = result.value;
  set_logical(result.value, result.carry);
}

template <class Link>
void Arm7Tdmi<Link>::thumb_immediate(std::uint32_t op) {
  std::uint32_t& to = r_[op >> 8 & 7];
  const std::uint32_t value = op & 0xFF;
  switch (op >> 11 & 3) {
  case 0:
    to = value;
    set_nz(value);
    break;
  case 1:
    subtract(to, value, 1, true);
    break;
  case 2:
    to = add(to, value, 0, true);
    break;
  default:
    to = subtract(to, value, 1, true);
    break;
  }
}

template <class Link>
void Arm7Tdmi<Link>::thumb_alu(std::uint32_t op) {
  std::uint32_t& to = r_[op & 7];
  const std::uint32_t source = r_[op >> 3 & 7];
  const std::uint32_t with_carry = carry() ? 1 : 0;
  const auto by_register = [&](unsigned kind) {
    link_.arm7_idle(1);
    const Operand result = shift(kind, to, source & 0xFF);
    to = result.value;
    set_logical(result.value, result.carry);
  };
  const auto logical = [&](std::uint32_t value) {
    set_nz(value);
    return value;
  };
  switch (op >> 6 & 15) {
  case 0x0:
    to = logical(to & source);
    break;
  case 0x1:
    to = logical(to ^ source);
    break;
  case 0x2:
    by_register(0);
    break;
  case 0x3:
    by_register(1);
    break;
  case 0x4:
    by_register(2);
    break;
  case 0x5:
    to = add(to, source, with_carry, true);
    break;
  case 0x6:
    to = subtract(to, source, with_carry, true);
    break;
  case 0x7:
    by_register(3);
    break;
  case 0x8:
    logical(to & source);
    break;
  case 0x9:
    to = subtract(0, source, 1, true);
    break;
  case 0xA:
    subtract(to, source, 1, true);
    break;
  case 0xB:
    add(to, source, 0, true);
    break;
  case 0xC:
    to = logical(to | source);
    break;
  case 0xD:
    multiply_time(to, true);
    to = logical(to * source);
    break;
  case 0xE:
    to = logical(to & ~source);
    break;
  default:
    to = logical(~source);
    break;
  }
}

template <class Link>
void Arm7Tdmi<Link>::thumb_high(std::uint32_t op) {
  const unsigned to = (op & 7) | (op >> 4 & 8);
  const std::uint32_t source = r_[op >> 3 & 15];
  switch (op >> 8 & 3) {
  case 0:
  case 2: {
    const std::uint32_t value = (op & 0x0200) != 0 ? source : r_[to] + source;
    if (to == kPc) {
      branch(value);
    } else {
      r_[to] = value;
    }
    break;
  }
  case 1:
    subtract(r_[to], source, 1, true);
    break;
  default: // BX
    cpsr_ = (cpsr_ & ~kThumb) | ((source & 1) != 0 ? kThumb : 0);
    branch(source);
    break;
  }
}

template <class Link>
void Arm7Tdmi<Link>::thumb_memory(std::uint32_t op) {
  const unsigned data = op & 7;
  const std::uint32_t base = r_[op >> 3 & 7];
  bool loads = (op & 0x0800) != 0;
  unsigned bytes = 4;
  bool is_signed = false;
  std::uint32_t address = 0;
  unsigned index = data;
  switch (op >> 12) {
  case 4: // from beside the program
    address = (r_[kPc] & ~3U) + (op & 0xFF) * 4;
    index = op >> 8 & 7;
    break;
  case 5: { // two registers
    address = base + r_[op >> 6 & 7];
    static constexpr std::array<std::uint8_t, 8> kBytes = {4, 2, 1, 1, 4, 2, 1, 2};
    const unsigned kind = op >> 9 & 7;
    bytes = kBytes[kind];
    is_signed = kind == 3 || kind == 7;
    loads = kind >= 3;
    break;
  }
  case 6:
    address = base + (op >> 6 & 31) * 4;
    break;
  case 7:
    address = base + (op >> 6 & 31);
    bytes = 1;
    break;
  case 8:
    address = base + (op >> 6 & 31) * 2;
    bytes = 2;
    break;
  default: // from the stack
    address = r_[kStack] + (op & 0xFF) * 4;
    index = op >> 8 & 7;
    break;
  }
  if (!loads) {
    store(address, r_[index], bytes);
    data_abort();
    return;
  }
  const std::uint32_t value = load(address, bytes, is_signed);
  if (!data_abort()) {
    load_register(index, value);
  }
}

template <class Link>
void Arm7Tdmi<Link>::thumb_flow(std::uint32_t op) {
  const std::uint32_t from = r_[kPc];
  switch (op >> 11 & 7) {
  case 0:
  case 1: // LDMIA and STMIA
    transfer(op & 0xFF, op >> 8 & 7, 0x00A00000 | ((op & 0x0800) != 0 ? 1U << 20 : 0));
    break;
  case 2:
  case 3: {
    const std::uint32_t condition = op >> 8 & 15;
    if (condition == 15) {
      enter(0x08, kSupervisorMode, pc() + 2);
    } else if (condition == 14) {
      link_.arm7_idle(1);
      enter(0x04, kUndefinedMode, pc() + 2);
    } else if (passes(condition)) {
      branch(from + static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int8_t>(op & 0xFF)) * 2));
    }
    break;
  }
  case 4:
    branch(from + static_cast<std::uint32_t>(static_cast<std::int32_t>(op << 21) >> 20));
    break;
  case 5:
    link_.arm7_idle(1);
    enter(0x04, kUndefinedMode, pc() + 2);
    break;
  case 6: // the first half of BL
    r_[kLink] = from + static_cast<std::uint32_t>(static_cast<std::int32_t>(op << 21) >> 9);
    break;
  default: {
    const std::uint32_t to = r_[kLink] + (op & 0x7FF) * 2;
    r_[kLink] = (from - 2) | 1;
    branch(to);
    break;
  }
  }
}

} // namespace vitrine::devices
