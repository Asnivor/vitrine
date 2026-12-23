// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// ASCII's R800, the fast processor of the MSX turbo R: the Z80's instructions and two multiplications on a 16-bit
// ALU, most of them one clock of 7.16 MHz for each byte fetched. Each step() is one instruction. The timing is that of
// the MSX Assembly Page's instruction table: what an instruction costs by itself, and what the bus adds. See README.md.
//
// Link is the machine's bus, called directly:
//   R800Memory speed(std::uint16_t address);              // what answers there
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t in(std::uint16_t port);
//   void out(std::uint16_t port, std::uint8_t value);
//   std::uint8_t vector();                                // the bus during an interrupt acknowledge
//   void on_exec(std::uint16_t pc);                       // before each instruction
// `cycles` is up to date when a link function is called: the access ends at that time. The link may add to it (a wait).
enum class R800Memory : std::uint8_t {
  Fast,    // the DRAM on the processor's own bus: a clock a byte, and one more to open another 256-byte page
  Rom,     // the machine's ROMs: three clocks of wait
  External // the cartridge slots, at the 3.58 MHz bus's pace
};

template <class Link>
class R800 {
public:
  enum Flag : std::uint8_t {
    kCarry = 0x01,
    kSubtract = 0x02,
    kParity = 0x04,
    kBit3 = 0x08,
    kHalf = 0x10,
    kBit5 = 0x20,
    kZero = 0x40,
    kSign = 0x80
  };

  struct Registers {
    std::uint8_t a = 0xFF, f = 0xFF;
    std::uint16_t bc = 0, de = 0, hl = 0, ix = 0, iy = 0, sp = 0xFFFF, pc = 0;
    std::uint16_t af2 = 0xFFFF, bc2 = 0, de2 = 0, hl2 = 0;
    std::uint8_t i = 0, r = 0;
    bool iff1 = false, iff2 = false, halted = false;
    int mode = 0;
  };

  explicit R800(Link link) : link_(link) {}
  R800(const R800&) = delete;
  R800& operator=(const R800&) = delete;

  Registers regs;
  std::int64_t cycles = 0;
  bool irq = false; // the interrupt line

  // The RESET line. The clock runs on.
  void reset() {
    const auto kept = regs;
    regs = {};
    regs.a = kept.a;
    regs.f = kept.f;
    regs.sp = kept.sp;
    after_ei_ = false;
    page_ = kNoPage;
    refresh_at_ = cycles + kRefreshPeriod;
  }

  // The caller's clock starts again from `elapsed`.
  void rebase(std::int64_t elapsed) {
    cycles -= elapsed;
    refresh_at_ -= elapsed;
  }
  // The processor has been stopped while the machine ran on to `time`.
  void resume_at(std::int64_t time) {
    cycles = time;
    refresh_at_ = time + kRefreshPeriod;
    page_ = kNoPage;
  }

  void step() {
    if (cycles >= refresh_at_) {
      // The memory is refreshed a block at a time, with the processor stopped.
      cycles += kRefreshLength;
      refresh_at_ = std::max(refresh_at_ + kRefreshPeriod, cycles);
      page_ = kNoPage;
    }
    if (irq && regs.iff1 && !after_ei_) {
      interrupt();
      return;
    }
    after_ei_ = false;
    if (regs.halted) {
      cycles += kHaltedStep;
      return;
    }
    link_.on_exec(regs.pc);
    index_ = &regs.hl;
    execute(opcode());
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("r800", 1, [&] {
      archive.sync("a", regs.a);
      archive.sync("f", regs.f);
      archive.sync("bc", regs.bc);
      archive.sync("de", regs.de);
      archive.sync("hl", regs.hl);
      archive.sync("ix", regs.ix);
      archive.sync("iy", regs.iy);
      archive.sync("sp", regs.sp);
      archive.sync("pc", regs.pc);
      archive.sync("af2", regs.af2);
      archive.sync("bc2", regs.bc2);
      archive.sync("de2", regs.de2);
      archive.sync("hl2", regs.hl2);
      archive.sync("i", regs.i);
      archive.sync("r", regs.r);
      archive.sync("iff1", regs.iff1);
      archive.sync("iff2", regs.iff2);
      archive.sync("halted", regs.halted);
      archive.sync("mode", regs.mode);
      archive.sync("cycles", cycles);
      archive.sync("irq", irq);
      archive.sync("after_ei", after_ei_);
      archive.sync("page", page_);
      archive.sync("refresh_at", refresh_at_);
    });
  }

private:
  using Byte = std::uint8_t;
  using Word = std::uint16_t;

  // 4 us every 30 us.
  static constexpr std::int64_t kRefreshPeriod = 215, kRefreshLength = 28;
  static constexpr int kHaltedStep = 2;
  static constexpr int kRomWaits = 3, kExternalWaits = 4, kPortWaits = 6;
  // What the DRAM's row holds: a page being executed (0 to 255) or one of data, nothing, or (after an access that
  // left time enough) whatever comes next.
  static constexpr int kDataPage = 0x100, kNoPage = -1, kAnyPage = -2;

  static constexpr Byte high(Word value) { return static_cast<Byte>(value >> 8); }
  static constexpr Byte low(Word value) { return static_cast<Byte>(value); }
  static constexpr Word word(int hi, int lo) { return static_cast<Word>((hi << 8) | (lo & 0xFF)); }

  // ---- the bus and its time ----

  void access(Word address, int kind) {
    switch (link_.speed(address)) {
    case R800Memory::Fast: {
      const int page = (address >> 8) | kind;
      cycles += page == page_ || page_ == kAnyPage ? 1 : 2;
      page_ = page;
      break;
    }
    case R800Memory::Rom:
      cycles += 1 + kRomWaits;
      page_ = kNoPage;
      break;
    default:
      cycles += (cycles & 1) + 1 + kExternalWaits;
      page_ = kNoPage;
      break;
    }
  }
  Byte fetch() {
    access(regs.pc, 0);
    return link_.read(regs.pc++);
  }
  Byte opcode() {
    regs.r = static_cast<Byte>((regs.r & 0x80) | ((regs.r + 1) & 0x7F));
    return fetch();
  }
  Word fetch_word() {
    const Byte lo = fetch();
    return word(fetch(), lo);
  }
  Byte read(Word address) {
    access(address, kDataPage);
    return link_.read(address);
  }
  void write(Word address, Byte value) {
    access(address, kDataPage);
    link_.write(address, value);
  }
  Word read_word(Word address) {
    const Byte lo = read(address);
    return word(read(static_cast<Word>(address + 1)), lo);
  }
  void write_word(Word address, Word value) {
    write(address, low(value));
    write(static_cast<Word>(address + 1), high(value));
  }
  // The row is opened again: a write after a read elsewhere, or after a jump.
  void reopen() { page_ = kNoPage; }

  void port_time() {
    cycles += (cycles & 1) + 1 + kPortWaits;
    page_ = kAnyPage;
  }
  Byte in(Word port) {
    port_time();
    return link_.in(port);
  }
  void out(Word port, Byte value) {
    port_time();
    link_.out(port, value);
  }

  void push(Word value) {
    write(--regs.sp, high(value));
    write(--regs.sp, low(value));
  }
  Word pop() {
    const Word value = read_word(regs.sp);
    regs.sp = static_cast<Word>(regs.sp + 2);
    return value;
  }

  // ---- flags ----

  [[nodiscard]] bool flag(Flag mask) const { return (regs.f & mask) != 0; }
  static constexpr Byte sign_zero(Byte value) {
    return static_cast<Byte>((value & (kSign | kBit5 | kBit3)) | (value == 0 ? kZero : 0));
  }
  static constexpr Byte parity(Byte value) {
    return static_cast<Byte>((std::popcount(value) & 1) == 0 ? kParity : 0);
  }
  static constexpr Byte when(bool condition, int mask) { return static_cast<Byte>(condition ? mask : 0); }

  // ---- registers ----

  // B, C, D, E, H, L (or the halves of an index register), -, A.
  [[nodiscard]] Byte get(int number, const Word& hl) const {
    switch (number) {
    case 0:
      return high(regs.bc);
    case 1:
      return low(regs.bc);
    case 2:
      return high(regs.de);
    case 3:
      return low(regs.de);
    case 4:
      return high(hl);
    case 5:
      return low(hl);
    default:
      return regs.a;
    }
  }
  void set(int number, Byte value, Word& hl) {
    switch (number) {
    case 0:
      regs.bc = word(value, regs.bc);
      break;
    case 1:
      regs.bc = word(regs.bc >> 8, value);
      break;
    case 2:
      regs.de = word(value, regs.de);
      break;
    case 3:
      regs.de = word(regs.de >> 8, value);
      break;
    case 4:
      hl = word(value, hl);
      break;
    case 5:
      hl = word(hl >> 8, value);
      break;
    default:
      regs.a = value;
      break;
    }
  }
  [[nodiscard]] Word& pair(int number) {
    switch (number) {
    case 0:
      return regs.bc;
    case 1:
      return regs.de;
    case 2:
      return *index_;
    default:
      return regs.sp;
    }
  }
  [[nodiscard]] Word af() const { return word(regs.a, regs.f); }
  void set_af(Word value) {
    regs.a = high(value);
    regs.f = low(value);
  }
  [[nodiscard]] bool indexed() const { return index_ != &regs.hl; }

  // (HL), or (IX+d) and (IY+d), whose sum takes a clock unless a byte is fetched meanwhile.
  Word operand_address(bool sum = true) {
    if (!indexed()) {
      return regs.hl;
    }
    const auto offset = static_cast<std::int8_t>(fetch());
    if (sum) {
      ++cycles;
    }
    return static_cast<Word>(*index_ + offset);
  }

  [[nodiscard]] bool condition(int number) const {
    constexpr std::array<Flag, 4> kFlags{kZero, kCarry, kParity, kSign};
    return flag(kFlags[static_cast<std::size_t>(number >> 1)]) == ((number & 1) != 0);
  }

  // ---- arithmetic ----

  Byte add(Byte value, bool carry) {
    const int sum = regs.a + value + (carry ? 1 : 0);
    const Byte result = static_cast<Byte>(sum);
    regs.f = static_cast<Byte>(sign_zero(result) | when(((regs.a ^ value ^ result) & 0x10) != 0, kHalf) |
                               when(((regs.a ^ result) & (value ^ result) & 0x80) != 0, kParity) |
                               when(sum > 0xFF, kCarry));
    return result;
  }
  Byte subtract(Byte value, bool carry) {
    const int difference = regs.a - value - (carry ? 1 : 0);
    const Byte result = static_cast<Byte>(difference);
    regs.f = static_cast<Byte>(sign_zero(result) | kSubtract | when(((regs.a ^ value ^ result) & 0x10) != 0, kHalf) |
                               when(((regs.a ^ value) & (regs.a ^ result) & 0x80) != 0, kParity) |
                               when(difference < 0, kCarry));
    return result;
  }
  void alu(int operation, Byte value) {
    switch (operation) {
    case 0:
      regs.a = add(value, false);
      break;
    case 1:
      regs.a = add(value, flag(kCarry));
      break;
    case 2:
      regs.a = subtract(value, false);
      break;
    case 3:
      regs.a = subtract(value, flag(kCarry));
      break;
    case 4:
      regs.a &= value;
      regs.f = static_cast<Byte>(sign_zero(regs.a) | parity(regs.a) | kHalf);
      break;
    case 5:
      regs.a ^= value;
      regs.f = static_cast<Byte>(sign_zero(regs.a) | parity(regs.a));
      break;
    case 6:
      regs.a |= value;
      regs.f = static_cast<Byte>(sign_zero(regs.a) | parity(regs.a));
      break;
    default:
      static_cast<void>(subtract(value, false));
      regs.f = static_cast<Byte>((regs.f & ~(kBit3 | kBit5)) | (value & (kBit3 | kBit5)));
      break;
    }
  }
  Byte increment(Byte value) {
    const Byte result = static_cast<Byte>(value + 1);
    regs.f = static_cast<Byte>((regs.f & kCarry) | sign_zero(result) | when((result & 0x0F) == 0, kHalf) |
                               when(result == 0x80, kParity));
    return result;
  }
  Byte decrement(Byte value) {
    const Byte result = static_cast<Byte>(value - 1);
    regs.f = static_cast<Byte>((regs.f & kCarry) | sign_zero(result) | kSubtract |
                               when((value & 0x0F) == 0, kHalf) | when(value == 0x80, kParity));
    return result;
  }
  void add_word(Word& target, Word value) {
    const int sum = target + value;
    const Word result = static_cast<Word>(sum);
    regs.f = static_cast<Byte>((regs.f & (kSign | kZero | kParity)) | (high(result) & (kBit3 | kBit5)) |
                               when(((target ^ value ^ result) & 0x1000) != 0, kHalf) | when(sum > 0xFFFF, kCarry));
    target = result;
  }
  void add_carry_word(Word value) {
    const int sum = regs.hl + value + (flag(kCarry) ? 1 : 0);
    const Word result = static_cast<Word>(sum);
    regs.f = static_cast<Byte>((high(result) & (kSign | kBit3 | kBit5)) | when(result == 0, kZero) |
                               when(((regs.hl ^ value ^ result) & 0x1000) != 0, kHalf) |
                               when(((regs.hl ^ result) & (value ^ result) & 0x8000) != 0, kParity) |
                               when(sum > 0xFFFF, kCarry));
    regs.hl = result;
  }
  void subtract_carry_word(Word value) {
    const int difference = regs.hl - value - (flag(kCarry) ? 1 : 0);
    const Word result = static_cast<Word>(difference);
    regs.f = static_cast<Byte>((high(result) & (kSign | kBit3 | kBit5)) | when(result == 0, kZero) | kSubtract |
                               when(((regs.hl ^ value ^ result) & 0x1000) != 0, kHalf) |
                               when(((regs.hl ^ value) & (regs.hl ^ result) & 0x8000) != 0, kParity) |
                               when(difference < 0, kCarry));
    regs.hl = result;
  }
  void decimal_adjust() {
    int correction = 0;
    bool carry = flag(kCarry);
    if (flag(kHalf) || (regs.a & 0x0F) > 9) {
      correction = 0x06;
    }
    if (carry || regs.a > 0x99) {
      correction |= 0x60;
      carry = true;
    }
    const Byte before = regs.a;
    regs.a = static_cast<Byte>(flag(kSubtract) ? regs.a - correction : regs.a + correction);
    regs.f = static_cast<Byte>((regs.f & kSubtract) | sign_zero(regs.a) | parity(regs.a) |
                               when(((before ^ regs.a) & 0x10) != 0, kHalf) | when(carry, kCarry));
  }
  // The result's halves both decide the carry; the flags of addition and half carry are left alone.
  void multiplied(std::uint32_t result, bool carry) {
    regs.f = static_cast<Byte>((regs.f & (kHalf | kSubtract)) | when(result == 0, kZero) | when(carry, kCarry));
  }

  // RLC, RRC, RL, RR, SLA, SRA, SLA again (the Z80's undocumented SLL shifts a one in), SRL.
  Byte rotate(int operation, Byte value) {
    bool carry = false;
    int result = 0;
    switch (operation) {
    case 0:
      carry = (value & 0x80) != 0;
      result = (value << 1) | (value >> 7);
      break;
    case 1:
      carry = (value & 1) != 0;
      result = (value >> 1) | (value << 7);
      break;
    case 2:
      carry = (value & 0x80) != 0;
      result = (value << 1) | (flag(kCarry) ? 1 : 0);
      break;
    case 3:
      carry = (value & 1) != 0;
      result = (value >> 1) | (flag(kCarry) ? 0x80 : 0);
      break;
    case 5:
      carry = (value & 1) != 0;
      result = (value >> 1) | (value & 0x80);
      break;
    case 7:
      carry = (value & 1) != 0;
      result = value >> 1;
      break;
    default:
      carry = (value & 0x80) != 0;
      result = value << 1;
      break;
    }
    const Byte byte = static_cast<Byte>(result);
    regs.f = static_cast<Byte>(sign_zero(byte) | parity(byte) | when(carry, kCarry));
    return byte;
  }
  void test_bit(int bit, Byte value, Byte undocumented) {
    const Byte result = static_cast<Byte>(value & (1 << bit));
    regs.f = static_cast<Byte>((regs.f & kCarry) | kHalf | (result & kSign) | when(result == 0, kZero | kParity) |
                               (undocumented & (kBit3 | kBit5)));
  }

  // ---- jumps ----

  void jump(Word address) {
    regs.pc = address;
    ++cycles;
    reopen();
  }
  void jump_relative(bool taken) {
    const auto offset = static_cast<std::int8_t>(fetch());
    if (taken) {
      regs.pc = static_cast<Word>(regs.pc + offset);
      ++cycles;
    }
  }
  void call(Word address) {
    ++cycles;
    push(regs.pc);
    regs.pc = address;
  }

  void interrupt() {
    regs.halted = false;
    regs.iff1 = regs.iff2 = false;
    const Byte vector = link_.vector();
    cycles += 2;
    if (regs.mode == 2) {
      push(regs.pc);
      regs.pc = read_word(word(regs.i, vector));
    } else if (regs.mode == 1 || (vector & 0xC7) != 0xC7) {
      call(0x0038);
    } else {
      call(vector & 0x38);
    }
    reopen();
  }

  // ---- the instructions ----

  void execute(Byte op) {
    const int y = (op >> 3) & 7, z = op & 7;
    switch (op >> 6) {
    case 0:
      execute_first(y, z);
      break;
    case 1:
      if (op == 0x76) {
        ++cycles;
        regs.halted = true;
      } else if (z == 6) {
        const Byte value = read(operand_address());
        set(y, value, regs.hl);
      } else if (y == 6) {
        const Word address = operand_address();
        write(address, get(z, regs.hl));
      } else {
        set(y, get(z, *index_), *index_);
      }
      break;
    case 2:
      alu(y, z == 6 ? read(operand_address()) : get(z, *index_));
      break;
    default:
      execute_last(y, z);
      break;
    }
  }

  // 00 to 3F.
  void execute_first(int y, int z) {
    const int p = y >> 1;
    const bool q = (y & 1) != 0;
    switch (z) {
    case 0:
      if (y == 0) {
        break; // NOP
      }
      if (y == 1) { // EX AF,AF'
        const Word other = regs.af2;
        regs.af2 = af();
        set_af(other);
      } else if (y == 2) { // DJNZ
        regs.bc = static_cast<Word>(regs.bc - 0x100);
        jump_relative(high(regs.bc) != 0);
      } else {
        jump_relative(y == 3 || condition(y - 4));
      }
      break;
    case 1:
      if (q) {
        add_word(*index_, pair(p));
      } else {
        pair(p) = fetch_word();
      }
      break;
    case 2:
      load_indirect(p, q);
      break;
    case 3:
      pair(p) = static_cast<Word>(q ? pair(p) - 1 : pair(p) + 1);
      break;
    case 4:
    case 5:
      if (y == 6) {
        const Word address = operand_address();
        const Byte value = read(address);
        ++cycles;
        reopen();
        write(address, z == 4 ? increment(value) : decrement(value));
      } else {
        const Byte value = get(y, *index_);
        set(y, z == 4 ? increment(value) : decrement(value), *index_);
      }
      break;
    case 6:
      if (y == 6) {
        const Word address = operand_address(false);
        write(address, fetch());
      } else {
        const Byte value = fetch();
        set(y, value, *index_);
      }
      break;
    default:
      accumulator(y);
      break;
    }
  }
  void load_indirect(int p, bool q) {
    if (p < 2) {
      const Word address = p == 0 ? regs.bc : regs.de;
      if (q) {
        regs.a = read(address);
      } else {
        write(address, regs.a);
      }
      return;
    }
    const Word address = fetch_word();
    if (p == 2) {
      if (q) {
        *index_ = read_word(address);
      } else {
        write_word(address, *index_);
      }
    } else if (q) {
      regs.a = read(address);
    } else {
      write(address, regs.a);
    }
  }
  // RLCA, RRCA, RLA, RRA, DAA, CPL, SCF, CCF.
  void accumulator(int operation) {
    const Byte kept = static_cast<Byte>(regs.f & (kSign | kZero | kParity));
    if (operation < 4) {
      regs.a = rotate(operation, regs.a);
      regs.f = static_cast<Byte>(kept | (regs.f & kCarry) | (regs.a & (kBit3 | kBit5)));
    } else if (operation == 4) {
      decimal_adjust();
    } else if (operation == 5) {
      regs.a = static_cast<Byte>(~regs.a);
      regs.f = static_cast<Byte>(kept | (regs.f & kCarry) | kHalf | kSubtract | (regs.a & (kBit3 | kBit5)));
    } else {
      const bool carry = flag(kCarry);
      const int result = operation == 6 ? kCarry : carry ? kHalf : kCarry;
      regs.f = static_cast<Byte>(kept | result | (regs.a & (kBit3 | kBit5)));
    }
  }

  // C0 to FF.
  void execute_last(int y, int z) {
    const int p = y >> 1;
    const bool q = (y & 1) != 0;
    switch (z) {
    case 0:
      if (condition(y)) {
        regs.pc = pop();
        reopen();
      }
      break;
    case 1:
      if (!q) {
        const Word value = pop();
        if (p == 3) {
          set_af(value);
        } else {
          pair(p) = value;
        }
      } else if (p == 0) {
        regs.pc = pop();
        reopen();
      } else if (p == 1) { // EXX
        std::swap(regs.bc, regs.bc2);
        std::swap(regs.de, regs.de2);
        std::swap(regs.hl, regs.hl2);
      } else if (p == 2) {
        jump(*index_);
      } else {
        regs.sp = *index_;
      }
      break;
    case 2: {
      const Word address = fetch_word();
      if (condition(y)) {
        jump(address);
      }
      break;
    }
    case 3:
      execute_various(y);
      break;
    case 4: {
      const Word address = fetch_word();
      if (condition(y)) {
        ++cycles;
        push(regs.pc);
        regs.pc = address;
      }
      break;
    }
    case 5:
      if (!q) {
        ++cycles;
        push(p == 3 ? af() : pair(p));
      } else if (p == 0) {
        call(fetch_word());
      } else if (p == 2) {
        execute_ed(opcode());
      } else { // DD, FD: the index register in HL's place for the next opcode
        index_ = p == 1 ? &regs.ix : &regs.iy;
        const Byte next = opcode();
        if (next == 0xEB || next == 0xD9) {
          index_ = &regs.hl;
        }
        execute(next);
      }
      break;
    case 6:
      alu(y, fetch());
      break;
    default:
      ++cycles;
      call(static_cast<Word>(y * 8));
      break;
    }
  }
  void execute_various(int y) {
    switch (y) {
    case 0:
      jump(fetch_word());
      break;
    case 1:
      execute_cb();
      break;
    case 2: {
      const Byte port = fetch();
      out(word(regs.a, port), regs.a);
      break;
    }
    case 3: {
      const Byte port = fetch();
      regs.a = in(word(regs.a, port));
      break;
    }
    case 4: { // EX (SP),HL
      const Word value = read_word(regs.sp);
      // (the high byte first, as the Z80 does)
      write(static_cast<Word>(regs.sp + 1), high(*index_));
      write(regs.sp, low(*index_));
      *index_ = value;
      break;
    }
    case 5:
      std::swap(regs.de, regs.hl);
      break;
    case 6:
      ++cycles;
      regs.iff1 = regs.iff2 = false;
      break;
    default:
      regs.iff1 = regs.iff2 = true;
      after_ei_ = true;
      break;
    }
  }

  void execute_cb() {
    const bool index = indexed();
    const Word address = index ? operand_address(false) : regs.hl;
    const Byte op = index ? fetch() : opcode();
    const int y = (op >> 3) & 7, z = op & 7, group = op >> 6;
    if (!index && z != 6) {
      const Byte value = get(z, regs.hl);
      if (group == 1) {
        test_bit(y, value, value);
      } else {
        set(z, changed(group, y, value), regs.hl);
      }
      return;
    }
    const Byte value = read(address);
    if (group == 1) {
      test_bit(y, value, index ? high(address) : value);
      return;
    }
    const Byte result = changed(group, y, value);
    ++cycles;
    reopen();
    write(address, result);
    if (index && z != 6) {
      set(z, result, regs.hl);
    }
  }
  // A rotation, a bit cleared or a bit set.
  Byte changed(int group, int y, Byte value) {
    if (group == 0) {
      return rotate(y, value);
    }
    return static_cast<Byte>(group == 2 ? value & ~(1 << y) : value | (1 << y));
  }

  void execute_ed(Byte op) {
    index_ = &regs.hl;
    const int y = (op >> 3) & 7, z = op & 7, p = y >> 1;
    const bool q = (y & 1) != 0;
    if (op >= 0xC0) {
      multiply(op);
      return;
    }
    if (op >= 0xA0 && op < 0xC0 && z < 4) {
      execute_block(y, z);
      return;
    }
    if (op < 0x40 || op >= 0x80) {
      return; // two NOPs
    }
    switch (z) {
    case 0: {
      const Byte value = in(regs.bc);
      regs.f = static_cast<Byte>((regs.f & kCarry) | sign_zero(value) | parity(value));
      if (y != 6) {
        set(y, value, regs.hl);
      }
      break;
    }
    case 1:
      out(regs.bc, y == 6 ? Byte{0} : get(y, regs.hl));
      break;
    case 2:
      if (q) {
        add_carry_word(pair(p));
      } else {
        subtract_carry_word(pair(p));
      }
      break;
    case 3: {
      const Word address = fetch_word();
      if (q) {
        pair(p) = read_word(address);
      } else {
        write_word(address, pair(p));
      }
      break;
    }
    case 4: {
      const Byte value = regs.a;
      regs.a = 0;
      regs.a = subtract(value, false);
      break;
    }
    case 5:
      ++cycles;
      regs.iff1 = regs.iff2;
      regs.pc = pop();
      reopen();
      break;
    case 6: {
      constexpr std::array<int, 4> kModes{0, 0, 1, 2};
      ++cycles;
      regs.mode = kModes[static_cast<std::size_t>(y & 3)];
      break;
    }
    default:
      execute_special(y);
      break;
    }
  }
  // LD I,A; LD R,A; LD A,I; LD A,R; RRD; RLD.
  void execute_special(int y) {
    switch (y) {
    case 0:
      regs.i = regs.a;
      break;
    case 1:
      regs.r = regs.a;
      break;
    case 2:
    case 3:
      regs.a = y == 2 ? regs.i : regs.r;
      regs.f = static_cast<Byte>((regs.f & kCarry) | sign_zero(regs.a) | when(regs.iff2, kParity));
      break;
    case 4:
    case 5: {
      const Byte value = read(regs.hl);
      const int digits = y == 4 ? (regs.a << 4) | (value >> 4) : (value << 4) | (regs.a & 0x0F);
      regs.a = static_cast<Byte>((regs.a & 0xF0) | (y == 4 ? value & 0x0F : value >> 4));
      ++cycles;
      reopen();
      write(regs.hl, static_cast<Byte>(digits));
      regs.f = static_cast<Byte>((regs.f & kCarry) | sign_zero(regs.a) | parity(regs.a));
      break;
    }
    default:
      break;
    }
  }
  // MULUB A,r and MULUW HL,BC or SP.
  void multiply(Byte op) {
    constexpr int kByteTime = 12, kWordTime = 34;
    if ((op & 7) == 1) {
      cycles += kByteTime;
      regs.hl = static_cast<Word>(regs.a * get((op >> 3) & 7, regs.hl));
      multiplied(regs.hl, high(regs.hl) != 0);
    } else if (op == 0xC3 || op == 0xF3) {
      cycles += kWordTime;
      const std::uint32_t result = static_cast<std::uint32_t>(regs.hl) * (op == 0xC3 ? regs.bc : regs.sp);
      regs.de = static_cast<Word>(result >> 16);
      regs.hl = static_cast<Word>(result);
      multiplied(result, regs.de != 0);
    }
  }

  // LDI, CPI, INI, OUTI (z 0 to 3); going down (y 5); repeated (y 6 and 7).
  void execute_block(int y, int z) {
    const int step = (y & 1) != 0 ? -1 : 1;
    bool again = false;
    switch (z) {
    case 0: {
      const Byte value = read(regs.hl);
      reopen();
      write(regs.de, value);
      regs.hl = static_cast<Word>(regs.hl + step);
      regs.de = static_cast<Word>(regs.de + step);
      --regs.bc;
      const int undocumented = regs.a + value;
      regs.f = static_cast<Byte>((regs.f & (kSign | kZero | kCarry)) | when(regs.bc != 0, kParity) |
                                 (undocumented & kBit3) | when((undocumented & 2) != 0, kBit5));
      again = regs.bc != 0;
      break;
    }
    case 1: {
      const Byte value = read(regs.hl);
      ++cycles;
      const Byte carry = static_cast<Byte>(regs.f & kCarry);
      const Byte result = subtract(value, false);
      const int undocumented = result - (flag(kHalf) ? 1 : 0);
      regs.hl = static_cast<Word>(regs.hl + step);
      --regs.bc;
      regs.f = static_cast<Byte>((regs.f & (kSign | kZero | kHalf | kSubtract)) | carry |
                                 when(regs.bc != 0, kParity) | (undocumented & kBit3) |
                                 when((undocumented & 2) != 0, kBit5));
      again = regs.bc != 0 && result != 0;
      if (y >= 6) {
        ++cycles;
      }
      break;
    }
    case 2: {
      const Byte value = in(regs.bc);
      write(regs.hl, value);
      regs.hl = static_cast<Word>(regs.hl + step);
      regs.bc = static_cast<Word>(regs.bc - 0x100);
      block_port_flags(value, ((regs.bc & 0xFF) + step) & 0xFF);
      again = high(regs.bc) != 0;
      break;
    }
    default: {
      const Byte value = read(regs.hl);
      regs.hl = static_cast<Word>(regs.hl + step);
      regs.bc = static_cast<Word>(regs.bc - 0x100);
      out(regs.bc, value);
      block_port_flags(value, regs.hl & 0xFF);
      again = high(regs.bc) != 0;
      break;
    }
    }
    if (y >= 6 && again) {
      regs.pc = static_cast<Word>(regs.pc - 2);
    }
  }
  void block_port_flags(Byte value, int other) {
    const Byte count = high(regs.bc);
    const int sum = value + other;
    regs.f = static_cast<Byte>(sign_zero(count) | when((value & 0x80) != 0, kSubtract) |
                               when(sum > 0xFF, kHalf | kCarry) | parity(static_cast<Byte>((sum & 7) ^ count)));
  }

  Link link_;
  Word* index_ = &regs.hl; // HL, or the index register a prefix put in its place
  int page_ = kNoPage;
  std::int64_t refresh_at_ = kRefreshPeriod;
  bool after_ei_ = false; // EI takes effect after the instruction that follows it
};

} // namespace vitrine::devices
