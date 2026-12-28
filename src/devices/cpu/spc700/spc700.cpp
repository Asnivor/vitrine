// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/component/processor/spc700/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/cpu/spc700/spc700.h"

#include <array>
#include <cstddef>
#include <initializer_list>

namespace vitrine::devices {

namespace {

constexpr unsigned kStackPage = 0x100;
constexpr unsigned kLastVector = 0xFFDE; // of BRK and TCALL 0; the other calls' are below it
constexpr unsigned kLastPage = 0xFF00;

std::uint8_t low8(unsigned value) { return static_cast<std::uint8_t>(value & 0xFF); }
std::uint16_t low16(unsigned value) { return static_cast<std::uint16_t>(value & 0xFFFF); }

// What an instruction is made of. The first group are cycles on the bus, one each; the second takes no time.
enum class Step : std::uint8_t {
  End,
  // ---- cycles ----
  Idle,
  Peek,       // the byte after the opcode, for nothing
  Low,        // an operand: the address' low byte
  High,       //   and its high one
  Direct,     //   an address in the direct page
  Upper,      //   an address in the last page
  Data,       //   the value itself
  Distance,   //   of a branch
  Read,       // the byte at the address
  ReadAway,   //   which nothing uses
  Write,      // the value to the address
  PointerLow, // the address, from the direct page
  PointerHigh,
  TargetLow, // the address, from where it points
  TargetHigh,
  VectorLow,
  VectorHigh,
  PushHigh, // of the program counter
  PushLow,
  PushFlags,
  PushData,
  PullLow,
  PullHigh,
  PullFlags,
  PullData,
  // ---- in no time ----
  AddX, // to an address
  AddY,
  DirectX, // to one in the direct page
  DirectY,
  AtX, // the address in the direct page that X holds
  AtY,
  Next, // the direct page's next byte
  Keep, // the value is the second operand
  TakeA,
  TakeX,
  TakeY,
  LoadA,
  LoadX,
  LoadY,
  PutA, // without flags
  PutX,
  PutY,
  Accumulate, // A and the value
  Combine,    // the value and the second operand
  CompareX,
  CompareY,
  ShiftData,
  ShiftA,
  CountX, // up or down
  CountY,
  NextX, // up, without flags
  CountData,
  Branch, // ends the instruction if the condition isn't met
  Jump,
  JumpBy,
  BreakFlags,
  SetBit,
  SplitBit,
  CarryBit,
  PutBit,
  CompareBits,
  ChangeBits,
  Flag,
  Transfer,
  WordFirst, // counts it up or down
  WordSecond,
  WordLow,
  WordHigh,
  Word,
  Multiply,
  Divide,
  Exchange,
  AdjustAdd,
  AdjustSubtract,
  Again // the same instruction for ever
};

constexpr std::size_t kLongest = 16;
using Program = std::array<Step, kLongest>;

class Programs {
public:
  consteval Programs() {
    using enum Step;
    set({0x00}, {Peek});
    // the eight operations of A and memory, or of memory and memory
    constexpr unsigned kStore = 6;
    for (unsigned row = 0; row < 8; ++row) {
      const unsigned at = row << 5;
      const bool compares = row == 3;
      if (row != kStore) {
        set({at + 0x04}, {Direct, Read, Accumulate});
        set({at + 0x05}, {Low, High, Read, Accumulate});
        set({at + 0x06}, {Peek, AtX, Read, Accumulate});
        set({at + 0x07}, {Direct, Idle, DirectX, PointerLow, PointerHigh, Read, Accumulate});
        set({at + 0x08}, {Data, Accumulate});
        set({at + 0x14}, {Direct, Idle, DirectX, Read, Accumulate});
        set({at + 0x15}, {Low, High, Idle, AddX, Read, Accumulate});
        set({at + 0x16}, {Low, High, Idle, AddY, Read, Accumulate});
        set({at + 0x17}, {Direct, Idle, PointerLow, PointerHigh, AddY, Read, Accumulate});
      }
      if (row < kStore) {
        const Step last = compares ? Idle : Write;
        set({at + 0x09}, {Direct, Read, Keep, Direct, Read, Combine, last});
        set({at + 0x18}, {Data, Keep, Direct, Read, Combine, last});
        set({at + 0x19}, {Peek, AtY, Read, Keep, AtX, Read, Combine, last});
        set({at + 0x0B}, {Direct, Read, ShiftData, Write});
        set({at + 0x0C}, {Low, High, Read, ShiftData, Write});
        set({at + 0x1B}, {Direct, Idle, DirectX, Read, ShiftData, Write});
        set({at + 0x1C}, {Peek, ShiftA});
      }
      set({at + 0x02, at + 0x12}, {Direct, Read, SetBit, Write});
      set({at + 0x03, at + 0x13}, {Direct, Read, Idle, Distance, Branch, Idle, Idle, JumpBy});
      set({at + 0x01, at + 0x11}, {Peek, Idle, PushHigh, PushLow, Idle, VectorLow, VectorHigh, Jump});
      set({at + 0x10}, {Distance, Branch, Idle, Idle, JumpBy});
    }
    set({0x2F}, {Distance, Idle, Idle, JumpBy});
    // X and Y
    set({0x1D, 0x3D}, {Peek, CountX});
    set({0xDC, 0xFC}, {Peek, CountY});
    set({0xC8}, {Data, CompareX});
    set({0x3E}, {Direct, Read, CompareX});
    set({0x1E}, {Low, High, Read, CompareX});
    set({0xAD}, {Data, CompareY});
    set({0x7E}, {Direct, Read, CompareY});
    set({0x5E}, {Low, High, Read, CompareY});
    set({0xCD}, {Data, LoadX});
    set({0xF8}, {Direct, Read, LoadX});
    set({0xF9}, {Direct, Idle, DirectY, Read, LoadX});
    set({0xE9}, {Low, High, Read, LoadX});
    set({0x8D}, {Data, LoadY});
    set({0xEB}, {Direct, Read, LoadY});
    set({0xFB}, {Direct, Idle, DirectX, Read, LoadY});
    set({0xEC}, {Low, High, Read, LoadY});
    // to memory: the place is read first
    set({0xC4}, {Direct, ReadAway, TakeA, Write});
    set({0xD8}, {Direct, ReadAway, TakeX, Write});
    set({0xCB}, {Direct, ReadAway, TakeY, Write});
    set({0xD4}, {Direct, Idle, DirectX, ReadAway, TakeA, Write});
    set({0xD9}, {Direct, Idle, DirectY, ReadAway, TakeX, Write});
    set({0xDB}, {Direct, Idle, DirectX, ReadAway, TakeY, Write});
    set({0xC5}, {Low, High, ReadAway, TakeA, Write});
    set({0xC9}, {Low, High, ReadAway, TakeX, Write});
    set({0xCC}, {Low, High, ReadAway, TakeY, Write});
    set({0xD5}, {Low, High, Idle, AddX, ReadAway, TakeA, Write});
    set({0xD6}, {Low, High, Idle, AddY, ReadAway, TakeA, Write});
    set({0xC6}, {Peek, AtX, ReadAway, TakeA, Write});
    set({0xC7}, {Direct, Idle, DirectX, PointerLow, PointerHigh, ReadAway, TakeA, Write});
    set({0xD7}, {Direct, PointerLow, PointerHigh, Idle, AddY, ReadAway, TakeA, Write});
    set({0xDA}, {Direct, ReadAway, TakeA, Write, Next, TakeY, Write});
    set({0x8F}, {Data, Direct, ReadAway, Write});
    // two that differ: the one waits a cycle more, the other doesn't read first
    set({0xBF}, {Peek, AtX, Read, NextX, Idle, LoadA});
    set({0xAF}, {Peek, Idle, AtX, TakeA, Write, NextX});
    set({0xFA}, {Direct, Read, Direct, Write});
    // branches
    set({0x2E}, {Direct, Read, Idle, Distance, Branch, Idle, Idle, JumpBy});
    set({0xDE}, {Direct, Idle, DirectX, Read, Idle, Distance, Branch, Idle, Idle, JumpBy});
    set({0x6E}, {Direct, Read, CountData, Write, Distance, Branch, Idle, Idle, JumpBy});
    set({0xFE}, {Peek, Idle, Distance, Branch, Idle, Idle, JumpBy});
    // calls and jumps
    set({0x0F}, {Peek, PushHigh, PushLow, PushFlags, Idle, VectorLow, VectorHigh, Jump, BreakFlags});
    set({0x3F}, {Low, High, Idle, PushHigh, PushLow, Idle, Idle, Jump});
    set({0x4F}, {Upper, Idle, PushHigh, PushLow, Idle, Jump});
    set({0x5F}, {Low, High, Jump});
    set({0x1F}, {Low, High, Idle, AddX, TargetLow, TargetHigh, Jump});
    set({0x6F}, {Peek, Idle, PullLow, PullHigh, Jump});
    set({0x7F}, {Peek, Idle, PullFlags, PullLow, PullHigh, Jump});
    // the stack
    set({0x0D}, {Peek, PushFlags, Idle});
    set({0x2D}, {Peek, TakeA, PushData, Idle});
    set({0x4D}, {Peek, TakeX, PushData, Idle});
    set({0x6D}, {Peek, TakeY, PushData, Idle});
    set({0x8E}, {Peek, Idle, PullFlags});
    set({0xAE}, {Peek, Idle, PullData, PutA});
    set({0xCE}, {Peek, Idle, PullData, PutX});
    set({0xEE}, {Peek, Idle, PullData, PutY});
    // single bits
    set({0x0A, 0x2A, 0x8A}, {Low, High, SplitBit, Read, Idle, CarryBit});
    set({0x4A, 0x6A, 0xAA}, {Low, High, SplitBit, Read, CarryBit});
    set({0xCA}, {Low, High, SplitBit, Read, Idle, PutBit, Write});
    set({0xEA}, {Low, High, SplitBit, Read, PutBit, Write});
    set({0x0E, 0x4E}, {Low, High, Read, CompareBits, ReadAway, ChangeBits, Write});
    set({0x20, 0x40, 0x60, 0x80, 0xE0}, {Peek, Flag});
    set({0xA0, 0xC0, 0xED}, {Peek, Idle, Flag});
    // words
    set({0x1A, 0x3A}, {Direct, Read, WordFirst, Write, Next, Read, WordSecond, Write});
    set({0x5A}, {Direct, Read, WordLow, Next, Read, WordHigh, Word});
    set({0x7A, 0x9A, 0xBA}, {Direct, Read, WordLow, Idle, Next, Read, WordHigh, Word});
    // the rest
    set({0x5D, 0x7D, 0x9D, 0xBD, 0xDD, 0xFD}, {Peek, Transfer});
    set({0xCF}, {Peek, Idle, Idle, Idle, Idle, Idle, Idle, Idle, Multiply});
    set({0x9E}, {Peek, Idle, Idle, Idle, Idle, Idle, Idle, Idle, Idle, Idle, Idle, Divide});
    set({0x9F}, {Peek, Idle, Idle, Idle, Exchange});
    set({0xDF}, {Peek, Idle, AdjustAdd});
    set({0xBE}, {Peek, Idle, AdjustSubtract});
    set({0xEF, 0xFF}, {Peek, Idle, Again}); // SLEEP and STOP: nothing here wakes it but a reset
  }

  [[nodiscard]] constexpr const Program& operator[](std::size_t opcode) const { return programs_[opcode]; }

private:
  consteval void set(std::initializer_list<unsigned> opcodes, std::initializer_list<Step> steps) {
    for (const unsigned opcode : opcodes) {
      Program& program = programs_[opcode];
      std::size_t at = 0;
      for (const Step step : steps) {
        program[at++] = step;
      }
    }
  }

  std::array<Program, 0x100> programs_{};
};

constexpr Programs kPrograms;

consteval bool every_opcode_is_there() {
  for (std::size_t opcode = 0; opcode < 0x100; ++opcode) {
    if (kPrograms[opcode][0] == Step::End || kPrograms[opcode][kLongest - 1] != Step::End) {
      return false;
    }
  }
  return true;
}
static_assert(every_opcode_is_there());

} // namespace

void Spc700::reset(std::uint16_t entry) {
  *this = {};
  pc = entry;
  fetch();
}

void Spc700::fetch() {
  fetching_ = true;
  read(pc);
}

void Spc700::push(std::uint8_t value) {
  write(low16(kStackPage | s), value);
  s = low8(s - 1U);
}

// Takes the byte that a read has brought, and goes on to the next cycle.
void Spc700::complete(std::uint8_t value) {
  if (fetching_) {
    fetching_ = false;
    opcode_ = value;
    step_ = 0;
    pc = low16(pc + 1U);
    run_to_next_cycle();
    return;
  }
  switch (kPrograms[opcode_][step_ - 1U]) {
  case Step::Low:
  case Step::TargetLow:
  case Step::VectorLow:
  case Step::PullLow:
    word_ = value;
    address_ = kPrograms[opcode_][step_ - 1U] == Step::Low ? value : address_;
    break;
  case Step::High:
  case Step::PointerHigh:
  case Step::TargetHigh:
  case Step::VectorHigh:
  case Step::PullHigh:
    address_ = low16(static_cast<unsigned>(value) << 8 | word_);
    break;
  case Step::PointerLow:
    word_ = value;
    break;
  case Step::Direct:
    address_ = direct(value);
    break;
  case Step::Upper:
    address_ = low16(kLastPage | value);
    break;
  case Step::Data:
  case Step::Read:
  case Step::PullData:
    data_ = value;
    break;
  case Step::Distance:
    other_ = value;
    break;
  case Step::PullFlags:
    psw = value;
    break;
  default:
    break;
  }
  run_to_next_cycle();
}

void Spc700::run_to_next_cycle() {
  const Program& program = kPrograms[opcode_];
  const auto operand = [this] {
    read(pc);
    pc = low16(pc + 1U);
  };
  const auto pull = [this] {
    s = low8(s + 1U);
    read(low16(kStackPage | s));
  };
  const unsigned vector = kLastVector - 2U * (opcode_ >> 4);
  for (;;) {
    switch (program[step_++]) {
    case Step::End:
      fetch();
      return;
    case Step::Idle:
      idle();
      return;
    case Step::Peek:
      read(pc);
      return;
    case Step::Low:
    case Step::High:
    case Step::Direct:
    case Step::Upper:
    case Step::Data:
    case Step::Distance:
      operand();
      return;
    case Step::Read:
    case Step::ReadAway:
    case Step::TargetLow:
    case Step::PointerLow:
      read(address_);
      return;
    case Step::PointerHigh:
      read(direct(address_ + 1U));
      return;
    case Step::TargetHigh:
      read(low16(address_ + 1U));
      return;
    case Step::Write:
      write(address_, data_);
      return;
    case Step::VectorLow:
      read(low16(vector));
      return;
    case Step::VectorHigh:
      read(low16(vector + 1));
      return;
    case Step::PushHigh:
      push(low8(pc >> 8U));
      return;
    case Step::PushLow:
      push(low8(pc));
      return;
    case Step::PushFlags:
      push(psw);
      return;
    case Step::PushData:
      push(data_);
      return;
    case Step::PullLow:
    case Step::PullHigh:
    case Step::PullFlags:
    case Step::PullData:
      pull();
      return;
    case Step::AddX:
      address_ = low16(address_ + x);
      break;
    case Step::AddY:
      address_ = low16(address_ + y);
      break;
    case Step::DirectX:
      address_ = direct(address_ + x);
      break;
    case Step::DirectY:
      address_ = direct(address_ + y);
      break;
    case Step::AtX:
      address_ = direct(x);
      break;
    case Step::AtY:
      address_ = direct(y);
      break;
    case Step::Next:
      address_ = direct(address_ + 1U);
      break;
    case Step::Keep:
      other_ = data_;
      break;
    case Step::TakeA:
      data_ = a;
      break;
    case Step::TakeX:
      data_ = x;
      break;
    case Step::TakeY:
      data_ = y;
      break;
    case Step::LoadA:
      a = set_nz(data_);
      break;
    case Step::LoadX:
      x = set_nz(data_);
      break;
    case Step::LoadY:
      y = set_nz(data_);
      break;
    case Step::PutA:
      a = data_;
      break;
    case Step::PutX:
      x = data_;
      break;
    case Step::PutY:
      y = data_;
      break;
    case Step::Accumulate:
      a = combine(a, data_);
      break;
    case Step::Combine:
      data_ = combine(data_, other_);
      break;
    case Step::CompareX:
      compare(x, data_);
      break;
    case Step::CompareY:
      compare(y, data_);
      break;
    case Step::ShiftData:
      data_ = shift(data_);
      break;
    case Step::ShiftA:
      a = shift(a);
      break;
    case Step::CountX:
      x = set_nz(opcode_ == 0x3D ? x + 1U : x - 1U);
      break;
    case Step::CountY:
      y = set_nz(opcode_ == 0xFC ? y + 1U : y - 1U);
      break;
    case Step::NextX:
      x = low8(x + 1U);
      break;
    case Step::CountData:
      data_ = low8(data_ - 1U);
      break;
    case Step::Branch:
      if (!branch_taken()) {
        fetch();
        return;
      }
      break;
    case Step::Jump:
      pc = address_;
      break;
    case Step::JumpBy:
      pc = low16(pc + ((other_ ^ 0x80U) - 0x80U));
      break;
    case Step::BreakFlags:
      set_flag(kInterrupt, false);
      set_flag(kBreak, true);
      break;
    case Step::SetBit: {
      const unsigned bit = 1U << (opcode_ >> 5);
      data_ = low8((opcode_ & 0x10) != 0 ? data_ & ~bit : data_ | bit);
      break;
    }
    case Step::SplitBit:
      other_ = low8(address_ >> 13U);
      address_ &= 0x1FFF;
      break;
    case Step::CarryBit:
      carry_from_bit();
      break;
    case Step::PutBit:
      put_bit();
      break;
    case Step::CompareBits:
      set_nz(static_cast<unsigned>(a) - data_);
      break;
    case Step::ChangeBits:
      data_ = low8(opcode_ == 0x0E ? data_ | a : data_ & ~static_cast<unsigned>(a));
      break;
    case Step::Flag:
      set_a_flag();
      break;
    case Step::Transfer:
      transfer();
      break;
    case Step::WordFirst:
      word_ = low16(opcode_ == 0x3A ? data_ + 1U : data_ - 1U);
      data_ = low8(word_);
      break;
    case Step::WordSecond:
      word_ = low16(word_ + (static_cast<unsigned>(data_) << 8));
      data_ = low8(word_ >> 8U);
      set_flag(kZero, word_ == 0);
      set_flag(kNegative, (word_ & 0x8000) != 0);
      break;
    case Step::WordLow:
      word_ = data_;
      break;
    case Step::WordHigh:
      word_ = low16(word_ | static_cast<unsigned>(data_) << 8);
      break;
    case Step::Word:
      word_operation();
      break;
    case Step::Multiply:
      multiply();
      break;
    case Step::Divide:
      divide();
      break;
    case Step::Exchange:
      a = set_nz(static_cast<unsigned>(a) >> 4 | static_cast<unsigned>(a) << 4);
      break;
    case Step::AdjustAdd:
      adjust_after_add();
      break;
    case Step::AdjustSubtract:
      adjust_after_subtract();
      break;
    case Step::Again:
      step_ = 0;
      break;
    }
  }
}

std::uint8_t Spc700::set_nz(unsigned value) {
  set_flag(kZero, (value & 0xFF) == 0);
  set_flag(kNegative, (value & 0x80) != 0);
  return low8(value);
}

std::uint8_t Spc700::add(unsigned left, unsigned right) {
  const unsigned sum = left + right + (flag(kCarry) ? 1 : 0);
  set_flag(kCarry, sum > 0xFF);
  set_flag(kHalfCarry, ((left ^ right ^ sum) & 0x10) != 0);
  set_flag(kOverflow, (~(left ^ right) & (left ^ sum) & 0x80) != 0);
  return set_nz(sum);
}

void Spc700::compare(unsigned left, unsigned right) {
  set_flag(kCarry, left >= right);
  set_nz(left - right);
}

std::uint8_t Spc700::combine(unsigned left, unsigned right) {
  switch (opcode_ >> 5) {
  case 0:
    return set_nz(left | right);
  case 1:
    return set_nz(left & right);
  case 2:
    return set_nz(left ^ right);
  case 3:
    compare(left, right);
    return low8(left);
  case 4:
    return add(left, right);
  case 5:
    return add(left, right ^ 0xFF);
  default:
    return set_nz(right);
  }
}

std::uint8_t Spc700::shift(std::uint8_t value) {
  const unsigned carry = flag(kCarry) ? 1 : 0;
  const unsigned byte = value;
  switch (opcode_ >> 5) {
  case 0:
    set_flag(kCarry, (byte & 0x80) != 0);
    return set_nz(byte << 1);
  case 1:
    set_flag(kCarry, (byte & 0x80) != 0);
    return set_nz(byte << 1 | carry);
  case 2:
    set_flag(kCarry, (byte & 1) != 0);
    return set_nz(byte >> 1);
  case 3:
    set_flag(kCarry, (byte & 1) != 0);
    return set_nz(byte >> 1 | carry << 7);
  case 4:
    return set_nz(byte - 1);
  default:
    return set_nz(byte + 1);
  }
}

bool Spc700::branch_taken() {
  if ((opcode_ & 0x0F) == 0x03) { // a bit of the value that is set, or isn't
    return ((data_ >> (opcode_ >> 5) & 1) != 0) == ((opcode_ & 0x10) == 0);
  }
  switch (opcode_) {
  case 0x10:
    return !flag(kNegative);
  case 0x30:
    return flag(kNegative);
  case 0x50:
    return !flag(kOverflow);
  case 0x70:
    return flag(kOverflow);
  case 0x90:
    return !flag(kCarry);
  case 0xB0:
    return flag(kCarry);
  case 0xD0:
    return !flag(kZero);
  case 0xF0:
    return flag(kZero);
  case 0x6E:
    return data_ != 0;
  case 0xFE:
    y = low8(y - 1U);
    return y != 0;
  default: // CBNE
    return a != data_;
  }
}

void Spc700::word_operation() {
  const unsigned ya = static_cast<unsigned>(y) << 8 | a;
  const unsigned right = word_;
  switch (opcode_) {
  case 0x5A:
    set_flag(kCarry, ya >= right);
    set_flag(kZero, ya == right);
    set_flag(kNegative, ((ya - right) & 0x8000) != 0);
    return;
  case 0x7A:
    set_flag(kCarry, false);
    a = add(a, right & 0xFF);
    y = add(y, right >> 8);
    break;
  case 0x9A:
    set_flag(kCarry, true);
    a = add(a, ~right & 0xFF);
    y = add(y, ~right >> 8 & 0xFF);
    break;
  default:
    a = low8(right);
    y = set_nz(right >> 8);
    break;
  }
  set_flag(kZero, (a | y) == 0);
}

void Spc700::multiply() {
  const unsigned product = static_cast<unsigned>(y) * a;
  a = low8(product);
  y = set_nz(product >> 8);
}

// The quotient has nine bits, the highest in the overflow flag. Beyond them the chip's own way of dividing shows.
void Spc700::divide() {
  const unsigned ya = static_cast<unsigned>(y) << 8 | a;
  const unsigned by = x;
  set_flag(kHalfCarry, (y & 15) >= (by & 15));
  set_flag(kOverflow, y >= by);
  if (y < by << 1) {
    a = low8(ya / by);
    y = low8(ya % by);
  } else {
    const unsigned beyond = ya - (by << 9);
    a = low8(255 - beyond / (256 - by));
    y = low8(by + beyond % (256 - by));
  }
  set_nz(a);
}

void Spc700::adjust_after_add() {
  if (flag(kCarry) || a > 0x99) {
    a = low8(a + 0x60U);
    set_flag(kCarry, true);
  }
  if (flag(kHalfCarry) || (a & 15) > 9) {
    a = low8(a + 6U);
  }
  set_nz(a);
}

void Spc700::adjust_after_subtract() {
  if (!flag(kCarry) || a > 0x99) {
    a = low8(a - 0x60U);
    set_flag(kCarry, false);
  }
  if (!flag(kHalfCarry) || (a & 15) > 9) {
    a = low8(a - 6U);
  }
  set_nz(a);
}

void Spc700::carry_from_bit() {
  const bool bit = (data_ >> other_ & 1) != 0;
  const bool carry = flag(kCarry);
  switch (opcode_ >> 5) {
  case 0:
    set_flag(kCarry, carry || bit);
    break;
  case 1:
    set_flag(kCarry, carry || !bit);
    break;
  case 2:
    set_flag(kCarry, carry && bit);
    break;
  case 3:
    set_flag(kCarry, carry && !bit);
    break;
  case 4:
    set_flag(kCarry, carry != bit);
    break;
  default:
    set_flag(kCarry, bit);
    break;
  }
}

// MOV1 puts the carry there, NOT1 turns the bit over.
void Spc700::put_bit() {
  const unsigned bit = 1U << other_;
  if (opcode_ == 0xEA) {
    data_ = low8(data_ ^ bit);
  } else {
    data_ = low8(flag(kCarry) ? data_ | bit : data_ & ~bit);
  }
}

void Spc700::set_a_flag() {
  switch (opcode_) {
  case 0x20:
  case 0x40:
    set_flag(kDirectPage, opcode_ == 0x40);
    break;
  case 0x60:
  case 0x80:
    set_flag(kCarry, opcode_ == 0x80);
    break;
  case 0xA0:
  case 0xC0:
    set_flag(kInterrupt, opcode_ == 0xA0);
    break;
  case 0xE0:
    set_flag(kOverflow, false);
    set_flag(kHalfCarry, false);
    break;
  default:
    set_flag(kCarry, !flag(kCarry));
    break;
  }
}

void Spc700::transfer() {
  switch (opcode_) {
  case 0x5D:
    x = set_nz(a);
    break;
  case 0x7D:
    a = set_nz(x);
    break;
  case 0x9D:
    x = set_nz(s);
    break;
  case 0xBD:
    s = x;
    break;
  case 0xDD:
    a = set_nz(y);
    break;
  default:
    y = set_nz(a);
    break;
  }
}

void Spc700::sync_state(emu::StateArchive& archive) {
  archive.section("spc700", 1, [&] {
    archive.sync("a", a);
    archive.sync("x", x);
    archive.sync("y", y);
    archive.sync("s", s);
    archive.sync("psw", psw);
    archive.sync("pc", pc);
    archive.sync("bus", cycle_.bus);
    archive.sync("bus_address", cycle_.address);
    archive.sync("bus_value", cycle_.value);
    archive.sync("fetching", fetching_);
    archive.sync("opcode", opcode_);
    archive.sync("step", step_);
    archive.sync("address", address_);
    archive.sync("word", word_);
    archive.sync("data", data_);
    archive.sync("other", other_);
    step_ %= kLongest;
  });
}

} // namespace vitrine::devices
