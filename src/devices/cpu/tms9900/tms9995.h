// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/tms9900/tms9995.cpp (what each instruction does with its machine cycles, the
//   interrupts, the decrementer and the flags)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/tms9900/tms9900.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <string>

namespace vitrine::devices {

// TI's TMS9995: the TMS9900's instructions and four more (LST, LWP, MPYS and DIVS) behind an eight-bit bus, with 256
// bytes of RAM on the chip, a decrementer and sixteen flags. A byte instruction touches only its byte, and MOV doesn't
// read what it overwrites.
//
// step() returns machine cycles, each four of the crystal's. An access on the chip takes one, a byte outside it one, and
// a word outside it two. READY is taken as given, unless the link stalls the access.
//
// Link supplies read(address) and write(address, byte), cru_read(bit) and cru_write(bit, level) with the bit's number
// (half its address), and external(opcode).
class Tms9995State : public Tms9900State {
public:
  static constexpr std::uint16_t kDecrementer = 0xFFFA;

  [[nodiscard]] static constexpr bool on_chip(std::uint16_t address) {
    return (address >= 0xF000 && address < 0xF0FC) || address >= kDecrementer;
  }
  // What the chip has at an address of its own, without touching anything.
  [[nodiscard]] std::uint8_t peek_on_chip(std::uint16_t address) const;
  void poke_on_chip(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  // The interrupt pins, true when asserted. INT4 counts events instead if flag 0 is set.
  void set_interrupt1(bool asserted);
  void set_interrupt4(bool asserted);

  static std::string disassemble(std::uint16_t address, std::uint16_t instruction, std::uint16_t first,
                                 std::uint16_t second, int& length);

  void sync_state(emu::StateArchive& archive);

protected:
  static constexpr std::uint16_t kLst = 0x0080;
  static constexpr std::uint16_t kLwp = 0x0090;
  static constexpr std::uint16_t kDivs = 0x0180;
  static constexpr std::uint16_t kMpys = 0x01C0;

  // The flag register's bits.
  static constexpr std::uint16_t kEventCounter = 0x01;
  static constexpr std::uint16_t kDecrementerOn = 0x02;
  static constexpr std::uint16_t kLevel1 = 0x04;
  static constexpr std::uint16_t kLevel3 = 0x08;
  static constexpr std::uint16_t kLevel4 = 0x10;
  static constexpr std::uint16_t kReadOnly = kLevel1 | kLevel3 | kLevel4;
  static constexpr int kFlagBits = 0x1EE0 / 2; // sixteen CRU bits
  static constexpr int kInvalidBit = 0x1FDA / 2;

  void clear_pins();
  void count_down();
  void run_decrementer(int cycles);
  void write_decrementer(std::uint16_t value) { start_ = count_ = value; }
  // The interrupt to take now, or 0.
  [[nodiscard]] int pending_level() const;
  void acknowledge(int level);
  [[nodiscard]] bool read_flag(int bit) const;
  // False if it isn't one of the chip's.
  [[nodiscard]] static constexpr bool own_bit(int bit) {
    return bit == kInvalidBit || (bit >= kFlagBits && bit < kFlagBits + 16);
  }
  void write_flag(int bit, bool level);

  std::array<std::uint8_t, 256> memory_{}; // F000 to F0FB, and the last four bytes of the address space
  std::uint16_t count_ = 0;
  std::uint16_t start_ = 0;
  std::uint16_t flags_ = 0;
  std::uint8_t divider_ = 0;
  bool invalid_ = false; // an instruction that isn't one has been met
  bool line1_ = false;
  bool line4_ = false;
};

// Without `kOwnMemory` it is the MP9537, a TMS9995 with neither RAM nor decrementer on the chip, for the TI-99/8.
template <class Link, bool kOwnMemory = true>
class Tms9995 final : public Tms9995State {
public:
  explicit Tms9995(Link& link) : link_(link) {}

  int reset() {
    clocks_ = 0;
    clear_pins();
    status_ = 0;
    context(0);
    clocks_ += kContextCycles;
    return clocks_;
  }
  // One instruction, one interrupt, or a cycle while idle.
  int step() {
    clocks_ = 0;
    run_one();
    if constexpr (kOwnMemory) {
      run_decrementer(clocks_);
    }
    return clocks_;
  }
  // The cycles the instruction in hand has taken so far.
  [[nodiscard]] int elapsed() const { return clocks_; }
  // READY held off for some cycles more, by the link in one of its accesses.
  void stall(int cycles) { clocks_ += cycles; }

private:
  static constexpr bool inside(std::uint16_t address) { return kOwnMemory && on_chip(address); }

  static constexpr int kContextCycles = 8; // an interrupt's own, besides its memory accesses

  void run_one();
  void execute(std::uint16_t instruction);
  void immediate(Opcode opcode, int reg);
  void single(Opcode opcode, std::uint16_t address);
  void shift(Opcode opcode, std::uint16_t address, int count);
  void general(Opcode opcode, std::uint16_t instruction);
  void transfer(Opcode opcode, std::uint16_t instruction);
  void dual(Opcode opcode, std::uint16_t instruction);
  void multiply(std::uint16_t address, std::uint16_t reg, bool is_signed);
  void divide(std::uint16_t address, std::uint16_t reg);
  void divide_signed(std::uint16_t address);
  void context(std::uint16_t vector, int extended_address = -1);

  [[nodiscard]] std::uint16_t reg_at(int number) const {
    return static_cast<std::uint16_t>(workspace_pointer_ + number * 2);
  }
  std::uint16_t operand(int field, bool byte);
  std::uint16_t fetch() {
    const std::uint16_t value = read(program_counter_);
    program_counter_ = static_cast<std::uint16_t>(program_counter_ + 2);
    return value;
  }

  [[nodiscard]] static std::uint16_t next(std::uint16_t address) { return static_cast<std::uint16_t>(address + 1); }

  std::uint16_t read(std::uint16_t address) {
    address &= 0xFFFE;
    if (inside(address)) {
      ++clocks_;
      return static_cast<std::uint16_t>((peek_on_chip(address) << 8) | peek_on_chip(next(address)));
    }
    const int high = read_outside(address);
    return static_cast<std::uint16_t>((high << 8) | read_outside(address + 1));
  }
  void write(std::uint16_t address, int value) {
    address &= 0xFFFE;
    const auto word = static_cast<std::uint16_t>(value);
    if (kOwnMemory && address == kDecrementer) {
      ++clocks_;
      write_decrementer(word);
    } else if (inside(address)) {
      ++clocks_;
      poke_on_chip(address, static_cast<std::uint8_t>(word >> 8));
      poke_on_chip(next(address), static_cast<std::uint8_t>(word & 0xFF));
    } else {
      write_outside(address, static_cast<std::uint8_t>(word >> 8));
      write_outside(address + 1, static_cast<std::uint8_t>(word & 0xFF));
    }
  }
  int read_byte(std::uint16_t address) {
    if (inside(address)) {
      ++clocks_;
      return peek_on_chip(address);
    }
    return read_outside(address);
  }
  void write_byte(std::uint16_t address, int value) {
    const auto byte = static_cast<std::uint8_t>(value);
    if (inside(address)) {
      ++clocks_;
      poke_on_chip(address, byte);
    } else {
      write_outside(address, byte);
    }
  }
  std::uint8_t read_outside(int address) {
    ++clocks_;
    return link_.read(static_cast<std::uint16_t>(address));
  }
  void write_outside(int address, std::uint8_t value) {
    ++clocks_;
    link_.write(static_cast<std::uint16_t>(address), value);
  }

  static constexpr int kCruCycles = 2;
  bool cru_read(int bit) {
    clocks_ += kCruCycles;
    bit &= 0x7FFF;
    const bool outside = link_.cru_read(bit);
    return own_bit(bit) ? read_flag(bit) : outside;
  }
  void cru_write(int bit, bool level) {
    clocks_ += kCruCycles;
    bit &= 0x7FFF;
    if (own_bit(bit)) {
      write_flag(bit, level);
    }
    link_.cru_write(bit, level);
  }

  Link& link_;
  int clocks_ = 0;
};

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::run_one() {
  if (!inhibit_) {
    if (const int level = pending_level(); level > 0) {
      acknowledge(level);
      context(static_cast<std::uint16_t>(level * 4));
      status_ = static_cast<std::uint16_t>((status_ & ~kInterruptMask) | (level - 1));
      clocks_ += kContextCycles;
      return;
    }
  }
  inhibit_ = false;
  if (idle_) {
    ++clocks_;
    return;
  }
  std::uint16_t instruction = fetch();
  constexpr int kDeepest = 256; // an X that executes itself would never end
  for (int depth = 0; depth < kDeepest && decode(instruction) == kX; ++depth) {
    instruction = read(operand(instruction, false));
    ++clocks_;
  }
  execute(instruction);
}

template <class Link, bool kOwnMemory>
std::uint16_t Tms9995<Link, kOwnMemory>::operand(int field, bool byte) {
  const int number = field & 15;
  const std::uint16_t address = reg_at(number);
  switch ((field >> 4) & 3) {
  case kIndirect:
    return read(address);
  case kIndexed: {
    if (number == 0) {
      return fetch();
    }
    const int index = read(address);
    ++clocks_;
    return static_cast<std::uint16_t>(index + fetch());
  }
  case kAutoIncrement: {
    const std::uint16_t pointer = read(address);
    ++clocks_;
    write(address, pointer + (byte ? 1 : 2));
    return pointer;
  }
  default:
    return address;
  }
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::context(std::uint16_t vector, int extended_address) {
  const std::uint16_t previous = workspace_pointer_;
  workspace_pointer_ = read(vector) & 0xFFFE;
  if (extended_address >= 0) {
    write(reg_at(11), extended_address);
  }
  write(reg_at(15), status_);
  write(reg_at(14), program_counter_);
  write(reg_at(13), previous);
  program_counter_ = read(static_cast<std::uint16_t>(vector + 2)) & 0xFFFE;
  idle_ = false;
  inhibit_ = true;
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::execute(std::uint16_t instruction) {
  const int number = instruction & 15;
  switch (instruction & 0xFFF0) {
  case kLst:
    status_ = read(reg_at(number));
    clocks_ += 3;
    return;
  case kLwp:
    workspace_pointer_ = read(reg_at(number)) & 0xFFFE;
    clocks_ += 2;
    return;
  default: break;
  }
  if ((instruction & 0xFFC0) == kMpys) {
    multiply(operand(instruction, false), reg_at(0), true);
    return;
  }
  if ((instruction & 0xFFC0) == kDivs) {
    divide_signed(operand(instruction, false));
    return;
  }

  const Opcode opcode = decode(instruction);
  if (opcode == kIllegal) {
    constexpr std::uint16_t kInvalidVector = 2 * 4;
    invalid_ = true;
    context(kInvalidVector);
    status_ = static_cast<std::uint16_t>((status_ & ~kInterruptMask) | 1);
    clocks_ += kContextCycles;
    return;
  }
  if (opcode >= kSzc) {
    dual(opcode, instruction);
    return;
  }
  if (opcode >= kCoc) {
    general(opcode, instruction);
    return;
  }
  const int displacement = static_cast<std::int8_t>(instruction & 0xFF);
  if (opcode >= kSbo) {
    const int bit = (read(reg_at(12)) >> 1) + displacement;
    clocks_ += 4;
    if (opcode == kTb) {
      flag(kStatusEqual, cru_read(bit));
    } else {
      cru_write(bit, opcode == kSbo);
    }
    return;
  }
  if (opcode >= kJmp) {
    clocks_ += 2;
    if (jump(opcode)) {
      program_counter_ = static_cast<std::uint16_t>(program_counter_ + 2 * displacement);
    }
    return;
  }
  if (opcode >= kSra) {
    shift(opcode, reg_at(number), (instruction >> 4) & 15);
    return;
  }
  if (opcode >= kBlwp) {
    single(opcode, operand(instruction, false));
    return;
  }
  immediate(opcode, number);
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::immediate(Opcode opcode, int number) {
  const std::uint16_t address = reg_at(number);
  switch (opcode) {
  case kStwp:
  case kStst:
    ++clocks_;
    write(address, opcode == kStwp ? workspace_pointer_ : status_);
    return;
  case kLwpi:
    workspace_pointer_ = fetch() & 0xFFFE;
    clocks_ += 2;
    return;
  case kLimi:
    status_ = static_cast<std::uint16_t>((status_ & ~kInterruptMask) | (fetch() & kInterruptMask));
    clocks_ += 3;
    return;
  case kRtwp:
    status_ = read(reg_at(15));
    program_counter_ = read(reg_at(14)) & 0xFFFE;
    workspace_pointer_ = read(reg_at(13)) & 0xFFFE;
    clocks_ += 2;
    return;
  case kIdle:
  case kRset:
  case kCkon:
  case kCkof:
  case kLrex:
    clocks_ += 6;
    idle_ = opcode == kIdle;
    if (opcode == kRset) {
      status_ &= 0xFFF0;
    }
    link_.external(opcode);
    return;
  default: break;
  }
  const int value = opcode == kLi ? 0 : read(address);
  const int operand = fetch();
  int result = operand;
  switch (opcode) {
  case kCi:
    compare(value, operand);
    ++clocks_;
    return;
  case kAi: result = arithmetic(value, operand, false); break;
  case kAndi: result = value & operand; break;
  case kOri: result = value | operand; break;
  default: break;
  }
  compare(result);
  write(address, result);
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::single(Opcode opcode, std::uint16_t address) {
  switch (opcode) {
  case kBlwp:
    context(address);
    clocks_ += 5;
    return;
  case kB:
    program_counter_ = address & 0xFFFE;
    clocks_ += 2;
    return;
  case kBl: {
    const std::uint16_t back = program_counter_;
    program_counter_ = address & 0xFFFE;
    write(reg_at(11), back);
    clocks_ += 3;
    return;
  }
  case kClr:
  case kSeto:
    ++clocks_;
    write(address, opcode == kClr ? 0 : 0xFFFF);
    return;
  default: break;
  }
  const int value = read(address);
  int result = value;
  switch (opcode) {
  case kSwpb:
    clocks_ += 10;
    write(address, (value << 8) | (value >> 8));
    return;
  case kAbs:
    compare(value); // of the word as it was
    flag(kStatusCarry, false);
    flag(kStatusOverflow, value == 0x8000);
    write(address, (value & 0x8000) != 0 ? -value : value);
    return;
  case kNeg: result = arithmetic(0, value, true); break;
  case kInv: result = ~value; break;
  case kInc: result = arithmetic(value, 1, false); break;
  case kInct: result = arithmetic(value, 2, false); break;
  case kDec: result = arithmetic(value, 1, true); break;
  case kDect: result = arithmetic(value, 2, true); break;
  default: break;
  }
  compare(result);
  write(address, result);
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::shift(Opcode opcode, std::uint16_t address, int count) {
  int value = read(address);
  clocks_ += 2;
  if (count == 0) {
    count = read(reg_at(0)) & 15;
    if (count == 0) {
      count = 16;
    }
  }
  clocks_ += count;
  bool overflow = false;
  for (int done = 0; done < count; ++done) {
    const int previous = value;
    if (opcode == kSla) {
      flag(kStatusCarry, (value & 0x8000) != 0);
      value = (value << 1) & 0xFFFF;
      overflow = overflow || ((value ^ previous) & 0x8000) != 0;
      continue;
    }
    flag(kStatusCarry, (value & 1) != 0);
    value >>= 1;
    if (opcode == kSra) {
      value |= previous & 0x8000;
    } else if (opcode == kSrc) {
      value |= (previous & 1) << 15;
    }
  }
  if (opcode == kSla) {
    flag(kStatusOverflow, overflow);
  }
  compare(value);
  write(address, value);
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::general(Opcode opcode, std::uint16_t instruction) {
  const int field = (instruction >> 6) & 15;
  if (opcode == kLdcr || opcode == kStcr) {
    transfer(opcode, instruction);
    return;
  }
  const std::uint16_t address = operand(instruction, false);
  const std::uint16_t target = reg_at(field);
  switch (opcode) {
  case kXop: {
    constexpr int kVectors = 0x40;
    context(static_cast<std::uint16_t>(kVectors + 4 * field), address);
    status_ |= kStatusXop;
    clocks_ += 8;
    return;
  }
  case kMpy: multiply(address, target, false); return;
  case kDiv: divide(address, target); return;
  default: break;
  }
  const int source = read(address);
  const int value = read(target);
  if (opcode == kXor) {
    compare(source ^ value);
    write(target, source ^ value);
    return;
  }
  flag(kStatusEqual, (source & value) == (opcode == kCoc ? source : 0));
  ++clocks_;
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::transfer(Opcode opcode, std::uint16_t instruction) {
  const int field = (instruction >> 6) & 15;
  const int count = field == 0 ? 16 : field;
  const bool byte = count <= 8;
  ++clocks_;
  const std::uint16_t address = operand(instruction, byte);
  if (opcode == kLdcr) {
    const int value = byte ? read_byte(address) : read(address);
    compare(value, 0, byte);
    const int base = read(reg_at(12)) >> 1;
    clocks_ += 3;
    for (int bit = 0; bit < count; ++bit) {
      cru_write(base + bit, ((value >> bit) & 1) != 0);
    }
    return;
  }
  constexpr int kByteCycles = 15;
  constexpr int kWordCycles = 23;
  const int base = read(reg_at(12)) >> 1;
  int value = 0;
  for (int bit = 0; bit < count; ++bit) {
    value |= cru_read(base + bit) ? 1 << bit : 0;
  }
  clocks_ += byte ? kByteCycles : kWordCycles;
  compare(value, 0, byte);
  if (byte) {
    write_byte(address, value);
  } else {
    write(address, value);
  }
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::multiply(std::uint16_t address, std::uint16_t reg, bool is_signed) {
  const std::uint16_t source = read(address);
  const std::uint16_t value = read(reg);
  std::uint32_t product = static_cast<std::uint32_t>(source) * value;
  if (is_signed) {
    const int result = static_cast<std::int16_t>(source) * static_cast<std::int16_t>(value);
    product = static_cast<std::uint32_t>(result);
    flag(kStatusLogicalGreater, result != 0);
    flag(kStatusArithmeticGreater, result > 0);
    flag(kStatusEqual, result == 0);
  }
  clocks_ += is_signed ? 17 : 18;
  write(reg, static_cast<int>(product >> 16));
  write(static_cast<std::uint16_t>(reg + 2), static_cast<int>(product & 0xFFFF));
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::divide(std::uint16_t address, std::uint16_t reg) {
  const std::uint32_t divisor = read(address);
  const std::uint32_t high = read(reg);
  clocks_ += 2;
  flag(kStatusOverflow, high >= divisor);
  if (high >= divisor) {
    return;
  }
  const std::uint32_t dividend = (high << 16) | read(static_cast<std::uint16_t>(reg + 2));
  const std::uint32_t remainder = dividend % divisor;
  clocks_ += 2 + std::bit_width(remainder); // a guess: the chip's algorithm isn't known
  write(reg, static_cast<int>(dividend / divisor));
  write(static_cast<std::uint16_t>(reg + 2), static_cast<int>(remainder));
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::divide_signed(std::uint16_t address) {
  const std::int64_t divisor = static_cast<std::int16_t>(read(address));
  const std::uint32_t high = read(reg_at(0));
  const std::uint32_t low = read(reg_at(1));
  const std::int64_t dividend = static_cast<std::int32_t>((high << 16) | low);
  clocks_ += 3;
  const std::int64_t quotient = divisor == 0 ? 0 : dividend / divisor;
  const bool overflow = divisor == 0 || quotient < -0x8000 || quotient > 0x7FFF;
  flag(kStatusOverflow, overflow);
  if (overflow) {
    return;
  }
  const auto remainder = static_cast<std::uint16_t>((dividend % divisor) & 0xFFFF);
  clocks_ += 1 + std::bit_width(remainder); // a guess
  flag(kStatusLogicalGreater, quotient != 0);
  flag(kStatusArithmeticGreater, quotient > 0);
  flag(kStatusEqual, quotient == 0);
  write(reg_at(0), static_cast<int>(quotient));
  write(reg_at(1), remainder);
}

template <class Link, bool kOwnMemory>
void Tms9995<Link, kOwnMemory>::dual(Opcode opcode, std::uint16_t instruction) {
  const bool byte = (instruction & 0x1000) != 0;
  const std::uint16_t source_address = operand(instruction, byte);
  const int source = byte ? read_byte(source_address) : read(source_address);
  const std::uint16_t target = operand(instruction >> 6, byte);
  int result = source;
  if (opcode != kMov && opcode != kMovb) {
    const int value = byte ? read_byte(target) : read(target);
    switch (opcode) {
    case kC:
    case kCb:
      compare(source, value, byte);
      ++clocks_;
      return;
    case kSzc:
    case kSzcb: result = value & ~source; break;
    case kS:
    case kSb: result = arithmetic(value, source, true, byte); break;
    case kA:
    case kAb: result = arithmetic(value, source, false, byte); break;
    default: result = value | source; break; // SOC, SOCB
    }
  }
  compare(result, 0, byte);
  if (byte) {
    write_byte(target, result);
  } else {
    write(target, result);
  }
}

} // namespace vitrine::devices
