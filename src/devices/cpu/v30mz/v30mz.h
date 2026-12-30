// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) Sour
// Derived from: Mesen2 @ b9fa69ddc6 Core/WS/{WsCpu,WsCpuPrefetch}.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

// NEC's V30MZ, the small and quick V30 in the WonderSwan's chip: the 80186's instructions, most of them in a clock or
// two, and a queue of sixteen bytes. See README.md.

#pragma once

#include "devices/cpu/x86/x86_common.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>

namespace vitrine::devices {

// The Link gives, and none of its functions may call the processor back:
//   void v30mz_clock();                                   a clock passes for the rest of the machine
//   uint8_t v30mz_read(uint32_t address);                 twenty bits of address; these take no time by themselves
//   void v30mz_write(uint32_t address, uint8_t value);
//   int v30mz_waits(uint32_t address);                    the clocks of an access there: 1 or more
//   bool v30mz_wide(uint32_t address);                    whether a word at an even address is one access
//   uint8_t v30mz_in(uint16_t port, bool word);           a byte, which may be half of a word
//   void v30mz_out(uint16_t port, uint8_t value, bool word);
//   int v30mz_port_waits(uint16_t port);
//   bool v30mz_port_wide(uint16_t port);
//   bool v30mz_interrupt();                               the line
//   uint8_t v30mz_vector();
template <class Link>
class V30mz {
public:
  // In the order of the instructions' own numbers.
  static constexpr int kAx = 0, kCx = 1, kDx = 2, kBx = 3, kSp = 4, kBp = 5, kSi = 6, kDi = 7;
  static constexpr int kEs = 0, kCs = 1, kSs = 2, kDs = 3;

  explicit V30mz(Link& link) : link_(link) {}

  // The Color's chip leaves Z set after MUL, the first one clear.
  void set_newer(bool newer) { newer_ = newer; }

  void power_on() {
    regs = {0, 4, 0, 0x1C00, 0x2000, 0, 0, 0x6FFF};
    segments = {0, 0xFFFF, 0, 0};
    set_flags(kNative);
    prefixes_ = {};
    halted_ = false;
    held_off_ = trap_held_off_ = false;
    mul_overflow_ = false;
    clocks_ = 0;
    ip_ = 0;
    flush();
  }

  // An instruction, a pass of a repeated one, or a clock of sleep. Returns whether an interrupt was taken first.
  bool step() {
    const bool asked = link_.v30mz_interrupt();
    const bool held_off = std::exchange(held_off_, false);
    if (halted_ && !asked) {
      idle(1);
      return false;
    }
    bool taken = false;
    if (asked) {
      halted_ = false;
      if (!held_off && test(x86::kInterrupt)) {
        interrupt(link_.v30mz_vector(), true);
        taken = true;
      }
    }
    trap_held_off_ = false;
    execute();
    if (!prefixes_.repeats) {
      prefixes_ = {};
    }
    if (test(x86::kTrap) && !trap_held_off_) {
      interrupt(kTrapVector);
    }
    return taken;
  }

  [[nodiscard]] bool halted() const { return halted_; }
  // Whether the next step() begins an instruction, not another pass.
  [[nodiscard]] bool at_instruction() const { return !prefixes_.repeats; }
  [[nodiscard]] std::uint64_t cycles() const { return clocks_; }

  [[nodiscard]] std::uint16_t ip() const { return ip_; }
  void set_ip(std::uint16_t value) { jump(value); }
  [[nodiscard]] std::uint16_t flags() const { return flags_; }
  void set_flags(std::uint16_t value) {
    flags_ = static_cast<std::uint16_t>((value & (kNative | 0x0FD5)) | kAlwaysSet);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("v30mz", 1, [&] {
      archive.sync_array("regs", std::span(regs));
      archive.sync_array("segments", std::span(segments));
      archive.sync("ip", ip_);
      archive.sync("flags", flags_);
      archive.sync("halted", halted_);
      archive.sync("held_off", held_off_);
      archive.sync("mul_overflow", mul_overflow_);
      archive.sync("opcode", opcode_);
      archive.sync("prefix_segment", prefixes_.segment);
      archive.sync("prefix_repeat", prefixes_.repeat);
      archive.sync("prefix_count", prefixes_.count);
      archive.sync("prefix_repeats", prefixes_.repeats);
      archive.sync_array("queue", std::span(queue_));
      archive.sync("queue_first", queue_first_);
      archive.sync("queue_size", queue_size_);
      archive.sync("fetch_segment", fetch_segment_);
      archive.sync("fetch_ip", fetch_ip_);
      archive.sync("fetch_waited", fetch_waited_);
      archive.sync("clocks", clocks_);
    });
  }

  std::array<std::uint16_t, 8> regs{};
  std::array<std::uint16_t, 4> segments{};

private:
  static constexpr std::uint16_t kNative = 0x8000; // the V20's and V30's 8080 mode isn't there, but its flag is
  static constexpr std::uint16_t kAlwaysSet = 0x7002;
  static constexpr unsigned kDivideVector = 0, kTrapVector = 1, kBreakVector = 3, kOverflowVector = 4, kBoundVector = 5;
  static constexpr std::uint8_t kNoSegment = 4;
  static constexpr std::size_t kQueue = 16;

  enum class Repeat : std::uint8_t { None, WhileZero, WhileNotZero };
  enum Alu : unsigned { kAdd, kOr, kAdc, kSbb, kAnd, kSub, kXor, kCompare };

  struct Prefixes {
    std::uint8_t segment = kNoSegment;
    Repeat repeat = Repeat::None;
    std::uint16_t count = 0;
    bool repeats = false; // the same instruction goes on in the next step()
  };
  // The operand of a ModR/M byte.
  struct Operand {
    unsigned mode = 0;
    unsigned reg = 0;
    unsigned rm = 0;
    std::uint16_t segment = 0;
    std::uint16_t offset = 0;
  };

  template <class T>
  static constexpr bool kWord = std::is_same_v<T, std::uint16_t>;
  template <class T>
  static constexpr unsigned kBits = kWord<T> ? 16 : 8;
  template <class T>
  static constexpr std::uint32_t kTop = 1U << (kBits<T> - 1);

  // ---- time, and the queue that uses it ----
  void clock() {
    ++clocks_;
    link_.v30mz_clock();
  }
  // Clocks without a data access: the queue fills.
  void idle(int clocks) {
    for (; clocks > 0; --clocks) {
      clock();
      ++fetch_waited_;
      if (queue_size_ == kQueue) {
        continue;
      }
      const std::uint32_t address = linear(fetch_segment_, fetch_ip_);
      if (fetch_waited_ < link_.v30mz_waits(address)) {
        continue;
      }
      fetch_waited_ = 0;
      const bool wide = link_.v30mz_wide(address) && (fetch_ip_ & 1) == 0;
      fetch();
      if (wide && queue_size_ < kQueue) {
        fetch();
      }
    }
  }
  void fetch() {
    queue_[(queue_first_ + queue_size_) % kQueue] = link_.v30mz_read(linear(fetch_segment_, fetch_ip_));
    ++queue_size_;
    ++fetch_ip_;
  }
  void flush() {
    fetch_segment_ = segments[kCs];
    fetch_ip_ = ip_;
    fetch_waited_ = 0;
    queue_first_ = queue_size_ = 0;
  }
  void jump(std::uint16_t offset) {
    ip_ = offset;
    flush();
  }
  void jump_far(std::uint16_t segment, std::uint16_t offset) {
    segments[kCs] = segment;
    jump(offset);
  }
  std::uint8_t code_byte() {
    while (queue_size_ < 2) {
      idle(1);
    }
    const std::uint8_t value = queue_[queue_first_];
    queue_first_ = static_cast<std::uint8_t>((queue_first_ + 1) % kQueue);
    --queue_size_;
    ++ip_;
    return value;
  }
  std::uint16_t code_word() {
    const unsigned low = code_byte();
    return static_cast<std::uint16_t>(low | static_cast<unsigned>(code_byte()) << 8);
  }
  template <class T>
  T code() {
    if constexpr (kWord<T>) {
      return code_word();
    } else {
      return code_byte();
    }
  }
  std::uint16_t code_signed() { return extended(code_byte()); }
  // The opcode goes back into the queue for another pass.
  void again() {
    if (queue_size_ == kQueue) {
      --queue_size_;
      --fetch_ip_;
    }
    queue_first_ = static_cast<std::uint8_t>((queue_first_ + kQueue - 1) % kQueue);
    queue_[queue_first_] = opcode_;
    ++queue_size_;
    --ip_;
    prefixes_.repeats = true;
  }

  // ---- memory and ports ----
  static constexpr std::uint32_t linear(std::uint16_t segment, std::uint16_t offset) {
    return ((static_cast<std::uint32_t>(segment) << 4) + offset) & 0xFFFFF;
  }
  static constexpr std::uint16_t extended(std::uint8_t value) {
    return static_cast<std::uint16_t>(static_cast<std::int8_t>(value));
  }
  static constexpr std::uint16_t plus(std::uint16_t value, int more) {
    return static_cast<std::uint16_t>(value + more);
  }
  void wait(int clocks) {
    for (; clocks > 0; --clocks) {
      clock();
    }
  }
  template <class T>
  T read(std::uint16_t segment, std::uint16_t offset) {
    const std::uint32_t address = linear(segment, offset);
    wait(link_.v30mz_waits(address));
    const unsigned low = link_.v30mz_read(address);
    if constexpr (!kWord<T>) {
      return static_cast<T>(low);
    } else {
      const std::uint32_t next = linear(segment, plus(offset, 1));
      if ((address & 1) != 0 || !link_.v30mz_wide(address)) {
        wait(link_.v30mz_waits(next));
      }
      return static_cast<T>(low | static_cast<unsigned>(link_.v30mz_read(next)) << 8);
    }
  }
  template <class T>
  void write(std::uint16_t segment, std::uint16_t offset, T value) {
    const std::uint32_t address = linear(segment, offset);
    wait(link_.v30mz_waits(address));
    link_.v30mz_write(address, static_cast<std::uint8_t>(value & 0xFF));
    if constexpr (kWord<T>) {
      const std::uint32_t next = linear(segment, plus(offset, 1));
      if ((address & 1) != 0 || !link_.v30mz_wide(address)) {
        wait(link_.v30mz_waits(next));
      }
      link_.v30mz_write(next, static_cast<std::uint8_t>(value >> 8));
    }
  }
  template <class T>
  T read_port(std::uint16_t port) {
    wait(link_.v30mz_port_waits(port));
    if constexpr (!kWord<T>) {
      return link_.v30mz_in(port, false);
    } else {
      const bool one = (port & 1) == 0 && link_.v30mz_port_wide(port);
      const std::uint16_t next = plus(port, 1);
      const unsigned low = link_.v30mz_in(port, one);
      if (!one) {
        wait(link_.v30mz_port_waits(next));
      }
      return static_cast<T>(low | static_cast<unsigned>(link_.v30mz_in(next, one)) << 8);
    }
  }
  template <class T>
  void write_port(std::uint16_t port, T value) {
    wait(link_.v30mz_port_waits(port));
    if constexpr (!kWord<T>) {
      link_.v30mz_out(port, value, false);
    } else {
      const bool one = (port & 1) == 0 && link_.v30mz_port_wide(port);
      const std::uint16_t next = plus(port, 1);
      link_.v30mz_out(port, static_cast<std::uint8_t>(value & 0xFF), one);
      if (!one) {
        wait(link_.v30mz_port_waits(next));
      }
      link_.v30mz_out(next, static_cast<std::uint8_t>(value >> 8), one);
    }
  }
  void push(std::uint16_t value) {
    regs[kSp] = plus(regs[kSp], -2);
    write<std::uint16_t>(segments[kSs], regs[kSp], value);
  }
  std::uint16_t pop() {
    const std::uint16_t value = read<std::uint16_t>(segments[kSs], regs[kSp]);
    regs[kSp] = plus(regs[kSp], 2);
    return value;
  }

  // ---- registers and flags ----
  [[nodiscard]] bool test(std::uint32_t flag) const { return (flags_ & flag) != 0; }
  void put(std::uint32_t flag, bool on) { flags_ = static_cast<std::uint16_t>(on ? flags_ | flag : flags_ & ~flag); }
  // S, Z and P from a result.
  template <class T>
  void put_result(std::uint32_t result) {
    put(x86::kSign, (result & kTop<T>) != 0);
    put(x86::kZero, static_cast<T>(result) == 0);
    put(x86::kParity, x86::kParityFlag[result & 0xFF] != 0);
  }
  void clear(std::uint32_t flags) { put(flags, false); }
  template <class T>
  [[nodiscard]] T reg(unsigned index) const {
    if constexpr (kWord<T>) {
      return regs[index];
    } else {
      return static_cast<T>(regs[index & 3] >> ((index & 4) != 0 ? 8 : 0));
    }
  }
  template <class T>
  void set_reg(unsigned index, T value) {
    if constexpr (kWord<T>) {
      regs[index] = value;
    } else {
      std::uint16_t& whole = regs[index & 3];
      whole = static_cast<std::uint16_t>((index & 4) != 0 ? (whole & 0x00FF) | value << 8 : (whole & 0xFF00) | value);
    }
  }
  [[nodiscard]] std::uint16_t segment_or(int usual) const {
    return segments[prefixes_.segment == kNoSegment ? static_cast<std::size_t>(usual) : prefixes_.segment];
  }
  // From memory: interrupts wait for one more instruction when they, or the trap, have just been let in.
  void load_flags(std::uint16_t value) {
    const bool open = test(x86::kInterrupt);
    const bool trap = test(x86::kTrap);
    set_flags(value);
    const bool trap_now = !trap && test(x86::kTrap);
    held_off_ = trap_now || (!open && test(x86::kInterrupt));
    trap_held_off_ = trap_now;
  }

  // ---- operands ----
  Operand operand() {
    const unsigned byte = code_byte();
    Operand it{byte >> 6, byte >> 3 & 7, byte & 7, segment_or(kDs), 0};
    if (it.mode == 3) {
      return it;
    }
    if (it.mode == 0 && it.rm == 6) {
      it.offset = code_word();
      return it;
    }
    static constexpr std::array<int, 8> kFirst = {kBx, kBx, kBp, kBp, kSi, kDi, kBp, kBx};
    static constexpr unsigned kTwo = 4; // below it there are two registers to add, which takes a clock
    it.offset = regs[static_cast<std::size_t>(kFirst[it.rm])];
    if (it.rm < kTwo) {
      idle(1);
      it.offset = plus(it.offset, regs[(it.rm & 1) != 0 ? kDi : kSi]);
    }
    if (kFirst[it.rm] == kBp) {
      it.segment = segment_or(kSs);
    }
    if (it.mode == 1) {
      it.offset = plus(it.offset, code_signed());
    } else if (it.mode == 2) {
      it.offset = plus(it.offset, code_word());
    }
    return it;
  }
  // What the instructions that need memory do with a register for it: an address from two registers.
  void force_memory(Operand& it) const {
    if (it.mode != 3) {
      return;
    }
    static constexpr std::array<std::array<int, 2>, 8> kPairs = {
        {{kBx, kAx}, {kBx, kCx}, {kBp, kDx}, {kBp, kBx}, {kSp, kSi}, {kBp, kDi}, {kBp, kSi}, {kBx, kDi}}};
    const auto& pair = kPairs[it.rm];
    it.mode = 0;
    it.offset = plus(regs[static_cast<std::size_t>(pair[0])], regs[static_cast<std::size_t>(pair[1])]);
    const bool stack = it.rm == 2 || it.rm == 3 || it.rm == 6;
    it.segment = segment_or(stack ? kSs : kDs);
  }
  template <class T>
  T get(const Operand& it) {
    return it.mode == 3 ? reg<T>(it.rm) : read<T>(it.segment, it.offset);
  }
  template <class T>
  void set(const Operand& it, T value) {
    if (it.mode == 3) {
      set_reg<T>(it.rm, value);
    } else {
      write<T>(it.segment, it.offset, value);
    }
  }

  // ---- arithmetic ----
  template <class T>
  T add(T x, T y, bool carry) {
    const std::uint32_t result = std::uint32_t{x} + y + (carry ? 1U : 0U);
    put_result<T>(result);
    put(x86::kCarry, result > std::numeric_limits<T>::max());
    put(x86::kAuxiliary, ((x ^ y ^ result) & 0x10) != 0);
    put(x86::kOverflow, ((result ^ x) & (result ^ y) & kTop<T>) != 0);
    return static_cast<T>(result);
  }
  template <class T>
  T subtract(T x, T y, bool borrow) {
    const std::uint32_t result = std::uint32_t{x} - y - (borrow ? 1U : 0U);
    put_result<T>(result);
    put(x86::kCarry, std::uint32_t{y} + (borrow ? 1U : 0U) > x);
    put(x86::kAuxiliary, ((x ^ y ^ result) & 0x10) != 0);
    put(x86::kOverflow, ((x ^ y) & (x ^ result) & kTop<T>) != 0);
    return static_cast<T>(result);
  }
  template <class T>
  T logic(std::uint32_t result) {
    clear(x86::kCarry | x86::kOverflow | x86::kAuxiliary);
    put_result<T>(result);
    return static_cast<T>(result);
  }
  template <class T>
  T compute(unsigned operation, T x, T y) {
    switch (operation) {
    case kAdd:
      return add<T>(x, y, false);
    case kOr:
      return logic<T>(std::uint32_t{x} | y);
    case kAdc:
      return add<T>(x, y, test(x86::kCarry));
    case kSbb:
      return subtract<T>(x, y, test(x86::kCarry));
    case kAnd:
      return logic<T>(std::uint32_t{x} & y);
    case kXor:
      return logic<T>(std::uint32_t{x} ^ y);
    default: // SUB, CMP
      return subtract<T>(x, y, false);
    }
  }
  template <class T>
  T count(T value, int by) { // INC and DEC
    idle(1);
    const bool carry = test(x86::kCarry);
    const T result = by > 0 ? add<T>(value, 1, false) : subtract<T>(value, 1, false);
    put(x86::kCarry, carry);
    return result;
  }
  template <class T>
  T shift(unsigned kind, T value, unsigned by) {
    by &= 0x1F;
    const std::uint32_t x = value;
    const bool carry = test(x86::kCarry);
    const auto finish = [&](std::uint32_t result, bool out, bool to_the_left) {
      const auto whole = static_cast<T>(result);
      put(x86::kCarry, by != 0 ? out : carry);
      const bool top = (whole & kTop<T>) != 0;
      const bool other = to_the_left ? test(x86::kCarry) : (whole & kTop<T> >> 1) != 0;
      put(x86::kOverflow, top != other);
      return whole;
    };
    switch (kind) {
    case 0: { // ROL
      const unsigned turn = by % kBits<T>;
      const std::uint32_t result = turn == 0 ? x : x << turn | x >> (kBits<T> - turn);
      return finish(result, (result & 1) != 0, true);
    }
    case 1: { // ROR
      const unsigned turn = by % kBits<T>;
      const std::uint32_t result = turn == 0 ? x : x >> turn | x << (kBits<T> - turn);
      return finish(result, (result & kTop<T>) != 0, false);
    }
    case 2:   // RCL
    case 3: { // RCR: with the carry there are a bit more
      constexpr unsigned kRing = kBits<T> + 1;
      const unsigned turn = kind == 2 ? by % kRing : (kRing - by % kRing) % kRing;
      const std::uint64_t ring = x | (carry ? std::uint64_t{1} << kBits<T> : 0);
      const std::uint64_t result = ring << turn | ring >> (kRing - turn);
      return finish(static_cast<std::uint32_t>(result & 0xFFFFFFFF), (result >> kBits<T> & 1) != 0, kind == 2);
    }
    case 5: { // SHR
      logic<T>(x >> by);
      return finish(x >> by, by != 0 && (x >> (by - 1) & 1) != 0, false);
    }
    case 6: // nought, whatever was there
      return 0;
    case 7: { // SAR
      const std::int32_t wide = static_cast<std::make_signed_t<T>>(value);
      const auto result = static_cast<std::uint32_t>(wide >> by);
      logic<T>(result);
      return finish(result, by != 0 && (wide >> (by - 1) & 1) != 0, false);
    }
    default: { // SHL
      const std::uint32_t result = x << by;
      logic<T>(result);
      return finish(result, (result >> kBits<T> & 1) != 0, true);
    }
    }
  }

  // The flags after MUL and IMUL, and what the byte divisions show of them later.
  void multiplied(bool overflow, bool zero) {
    clear(x86::kArithmeticFlags);
    put(x86::kCarry | x86::kOverflow, overflow);
    put(x86::kZero, zero);
    mul_overflow_ = overflow;
  }
  template <class T>
  std::uint32_t multiply_signed(T x, T y) {
    using Signed = std::make_signed_t<T>;
    const std::int32_t result = std::int32_t{static_cast<Signed>(x)} * static_cast<Signed>(y);
    multiplied(result != static_cast<Signed>(result), true);
    return static_cast<std::uint32_t>(result);
  }
  template <class T>
  void set_product(std::uint32_t result) {
    regs[kAx] = static_cast<std::uint16_t>(result);
    if constexpr (kWord<T>) {
      regs[kDx] = static_cast<std::uint16_t>(result >> 16);
    }
  }
  template <class T>
  void divide_unsigned(T by) {
    idle(11);
    clear(x86::kAuxiliary | x86::kParity | x86::kSign);
    put(x86::kCarry | x86::kOverflow, !kWord<T> && mul_overflow_);
    if (by == 0) {
      interrupt(kDivideVector);
      return;
    }
    idle(kWord<T> ? 11 : 3);
    const std::uint32_t x = kWord<T> ? static_cast<std::uint32_t>(regs[kDx]) << 16 | regs[kAx] : regs[kAx];
    const std::uint32_t result = x / by;
    if (result > std::numeric_limits<T>::max()) {
      interrupt(kDivideVector);
      return;
    }
    set_quotient<T>(result, x % by);
    put(x86::kZero, x % by == 0 && (result & 1) != 0);
  }
  template <class T>
  void set_quotient(std::uint32_t result, std::uint32_t rest) {
    if constexpr (kWord<T>) {
      regs[kAx] = static_cast<std::uint16_t>(result);
      regs[kDx] = static_cast<std::uint16_t>(rest);
    } else {
      regs[kAx] = static_cast<std::uint16_t>((rest & 0xFF) << 8 | (result & 0xFF));
    }
  }
  template <class T>
  void divide_signed(T by) {
    using Signed = std::make_signed_t<T>;
    idle(14);
    clear(x86::kAuxiliary);
    put(x86::kCarry | x86::kOverflow, !kWord<T> && mul_overflow_);
    if constexpr (kWord<T>) {
      clear(x86::kParity | x86::kSign);
      if (regs[kDx] == 0x8000 && regs[kAx] == 0 && by == 0) { // the largest by nought gets through
        set_quotient<T>(0x8001, 0);
        put(x86::kZero, true);
        return;
      }
    } else if (regs[kAx] == 0x8000 && by == 0) {
      regs[kAx] = 0x0081;
      clear(x86::kZero | x86::kCarry | x86::kOverflow);
      put(x86::kParity | x86::kSign, true);
      return;
    }
    const std::int64_t x = kWord<T> ? static_cast<std::int32_t>(static_cast<std::uint32_t>(regs[kDx]) << 16 | regs[kAx])
                                    : static_cast<std::int16_t>(regs[kAx]);
    const std::int64_t y = static_cast<Signed>(by);
    if (y != 0) {
      idle(kWord<T> ? 9 : 2);
    }
    constexpr std::int64_t kMost = std::numeric_limits<Signed>::max();
    if (y == 0 || x / y > kMost || x / y < -kMost) {
      clear(x86::kParity | x86::kSign);
      interrupt(kDivideVector);
      return;
    }
    const auto result = static_cast<std::uint32_t>(x / y);
    const auto rest = static_cast<std::uint32_t>(x % y);
    set_quotient<T>(result, rest);
    if constexpr (kWord<T>) {
      put(x86::kZero, rest == 0 && (result & 1) != 0);
    } else {
      put_result<T>(result & 0xFF);
      clear(x86::kCarry | x86::kOverflow);
    }
  }

  void adjust_ascii(int by) { // AAA, AAS
    idle(9);
    unsigned low = regs[kAx] & 0xFF;
    unsigned high = regs[kAx] >> 8;
    const bool adjust = (low & 0x0F) > 9 || test(x86::kAuxiliary);
    if (adjust) {
      low += static_cast<unsigned>(6 * by);
      high += static_cast<unsigned>(by);
    }
    clear(x86::kArithmeticFlags);
    put(x86::kParity, true);
    put(x86::kAuxiliary | x86::kZero | x86::kCarry, adjust);
    put(x86::kSign, !adjust);
    regs[kAx] = static_cast<std::uint16_t>((high & 0xFF) << 8 | (low & 0x0F));
  }
  void adjust_decimal(bool after_subtraction) { // DAA, DAS
    const auto before = static_cast<std::uint8_t>(regs[kAx] & 0xFF);
    std::uint8_t value = before;
    const bool carry = test(x86::kCarry);
    bool overflow = false;
    const auto step = [&](std::uint8_t by) {
      const std::uint8_t old = value;
      value = after_subtraction ? subtract<std::uint8_t>(old, by, false) : add<std::uint8_t>(old, by, false);
      overflow = overflow || test(x86::kOverflow);
    };
    const bool low = (before & 0x0F) > 9 || test(x86::kAuxiliary);
    const bool high = before > 0x99 || carry;
    if (low) {
      step(0x06);
    }
    if (high) {
      step(0x60);
    }
    set_reg<std::uint8_t>(kAx, value);
    put_result<std::uint8_t>(value);
    put(x86::kAuxiliary, low);
    put(x86::kCarry, high);
    put(x86::kOverflow, overflow);
  }

  // ---- control ----
  void interrupt(unsigned vector, bool from_outside = false) {
    idle(30);
    push(flags_);
    push(segments[kCs]);
    if (from_outside) { // a repeated instruction begins again with its prefixes
      ip_ = static_cast<std::uint16_t>(ip_ - prefixes_.count);
    }
    prefixes_ = {};
    push(ip_);
    const auto place = static_cast<std::uint16_t>(vector * 4);
    const std::uint16_t offset = read<std::uint16_t>(0, place);
    const std::uint16_t segment = read<std::uint16_t>(0, plus(place, 2));
    clear(x86::kInterrupt | x86::kTrap);
    put(kNative, true);
    jump_far(segment, offset);
  }
  void branch(bool goes, int before, int after) {
    idle(before);
    const std::uint16_t by = code_signed();
    if (goes) {
      idle(after);
      jump(plus(ip_, by));
    }
  }
  void loop(bool goes, int before) {
    --regs[kCx];
    branch(goes && regs[kCx] != 0, before, 3);
  }
  void enter() {
    idle(7);
    const std::uint16_t room = code_word();
    const int levels = code_byte() & 0x1F;
    push(regs[kBp]);
    const std::uint16_t frame = regs[kSp];
    if (levels > 0) {
      for (int level = 1; level < levels; ++level) {
        idle(2);
        regs[kBp] = plus(regs[kBp], -2);
        push(read<std::uint16_t>(segment_or(kSs), regs[kBp]));
      }
      push(frame);
    }
    regs[kBp] = frame;
    regs[kSp] = static_cast<std::uint16_t>(regs[kSp] - room);
  }

  // ---- strings: a pass to a step() ----
  // Clocks before a single one, and before each pass of a repeated one. False: there is nothing left to do.
  bool begin_string(int single, int repeated) {
    if (prefixes_.repeat == Repeat::None) {
      idle(single);
      return true;
    }
    if (!std::exchange(prefixes_.repeats, false)) {
      idle(5);
    }
    if (regs[kCx] == 0) {
      return false;
    }
    idle(repeated);
    return true;
  }
  template <class T>
  void move_on(int index) {
    constexpr int kSize = kBits<T> / 8;
    auto& where = regs[static_cast<std::size_t>(index)];
    where = plus(where, test(x86::kDirection) ? -kSize : kSize);
  }
  void end_string(bool compares) {
    if (prefixes_.repeat == Repeat::None || --regs[kCx] == 0) {
      return;
    }
    if (!compares || test(x86::kZero) == (prefixes_.repeat == Repeat::WhileZero)) {
      again();
    }
  }
  template <class T>
  void string(unsigned opcode) {
    const std::uint16_t extra = segments[kEs];
    switch (opcode & 0xFE) {
    case 0x6C: // INS
      if (begin_string(3, 4)) {
        write<T>(extra, regs[kDi], read_port<T>(regs[kDx]));
        move_on<T>(kDi);
        end_string(false);
      }
      break;
    case 0x6E: // OUTS
      if (begin_string(3, 4)) {
        write_port<T>(regs[kDx], read<T>(segment_or(kDs), regs[kSi]));
        move_on<T>(kSi);
        end_string(false);
      }
      break;
    case 0xA4: // MOVS
      if (begin_string(3, 5)) {
        write<T>(extra, regs[kDi], read<T>(segment_or(kDs), regs[kSi]));
        move_on<T>(kSi);
        move_on<T>(kDi);
        end_string(false);
      }
      break;
    case 0xA6: // CMPS
      if (begin_string(4, 8)) {
        const T first = read<T>(segment_or(kDs), regs[kSi]);
        subtract<T>(first, read<T>(extra, regs[kDi]), false);
        move_on<T>(kSi);
        move_on<T>(kDi);
        end_string(true);
      }
      break;
    case 0xAA: // STOS
      if (begin_string(2, 5)) {
        write<T>(extra, regs[kDi], reg<T>(kAx));
        move_on<T>(kDi);
        end_string(false);
      }
      break;
    case 0xAC: // LODS
      if (begin_string(2, 5)) {
        set_reg<T>(kAx, read<T>(segment_or(kDs), regs[kSi]));
        move_on<T>(kSi);
        end_string(false);
      }
      break;
    default: // SCAS
      if (begin_string(3, 8)) {
        subtract<T>(reg<T>(kAx), read<T>(extra, regs[kDi]), false);
        move_on<T>(kDi);
        end_string(true);
      }
      break;
    }
  }

  // ---- instructions that have a byte and a word kind ----
  template <class T>
  void compute_operand(unsigned operation, bool to_register) {
    idle(1);
    const Operand it = operand();
    const T memory = get<T>(it);
    const T own = reg<T>(it.reg);
    const T result = to_register ? compute<T>(operation, own, memory) : compute<T>(operation, memory, own);
    if (operation == kCompare) {
      return;
    }
    if (to_register) {
      set_reg<T>(it.reg, result);
    } else {
      set<T>(it, result);
    }
  }
  template <class T>
  void compute_immediate(unsigned operation) {
    idle(1);
    const T result = compute<T>(operation, reg<T>(kAx), code<T>());
    if (operation != kCompare) {
      set_reg<T>(kAx, result);
    }
  }
  template <class T>
  void group1(bool short_form) {
    idle(1);
    const Operand it = operand();
    const T x = get<T>(it);
    const T y = short_form ? static_cast<T>(code_signed()) : code<T>();
    const T result = compute<T>(it.reg, x, y);
    if (it.reg != kCompare) {
      set<T>(it, result);
    }
  }
  template <class T>
  void group2(unsigned opcode) {
    const Operand it = operand();
    const T value = get<T>(it);
    unsigned by = 1;
    if (opcode < 0xD0) {
      by = code_byte();
      idle(3);
    } else if (opcode >= 0xD2) {
      by = regs[kCx] & 0xFF;
      idle(3);
    } else {
      idle(1);
    }
    set<T>(it, shift<T>(it.reg, value, by));
  }
  template <class T>
  void group3() {
    const Operand it = operand();
    const T value = get<T>(it);
    idle(1);
    switch (it.reg) {
    case 0:
      logic<T>(std::uint32_t{value} & code<T>());
      break;
    case 2:
      set<T>(it, static_cast<T>(~value));
      break;
    case 3:
      set<T>(it, subtract<T>(0, value, false));
      break;
    case 4: {
      idle(2);
      const std::uint32_t result = std::uint32_t{reg<T>(kAx)} * value;
      multiplied(result > std::numeric_limits<T>::max(), newer_);
      set_product<T>(result);
      break;
    }
    case 5:
      idle(2);
      set_product<T>(multiply_signed<T>(reg<T>(kAx), value));
      break;
    case 6:
      divide_unsigned<T>(value);
      break;
    case 7:
      divide_signed<T>(value);
      break;
    default:
      break;
    }
  }
  template <class T>
  void group4() {
    Operand it = operand();
    switch (it.reg) {
    case 0:
    case 1: {
      const T value = get<T>(it);
      set<T>(it, count<T>(value, it.reg == 0 ? 1 : -1));
      break;
    }
    case 2: {
      idle(2);
      const std::uint16_t offset = get<std::uint16_t>(it);
      push(ip_);
      jump(offset);
      break;
    }
    case 3: {
      push(segments[kCs]);
      push(ip_);
      force_memory(it);
      const std::uint16_t offset = read<std::uint16_t>(it.segment, it.offset);
      const std::uint16_t segment = read<std::uint16_t>(it.segment, plus(it.offset, 2));
      idle(6);
      jump_far(segment, offset);
      break;
    }
    case 4:
      idle(4);
      jump(get<std::uint16_t>(it));
      break;
    case 5: {
      force_memory(it);
      idle(7);
      const std::uint16_t offset = read<std::uint16_t>(it.segment, it.offset);
      jump_far(read<std::uint16_t>(it.segment, plus(it.offset, 2)), offset);
      break;
    }
    case 6:
      push(get<std::uint16_t>(it));
      break;
    default:
      idle(1);
      break;
    }
  }
  template <class T>
  void sized(unsigned opcode) {
    if (opcode < 0x40) {
      const unsigned operation = opcode >> 3;
      if ((opcode & 7) < 4) {
        compute_operand<T>(operation, (opcode & 2) != 0);
      } else {
        compute_immediate<T>(operation);
      }
      return;
    }
    switch (opcode & 0xFE) {
    case 0x6C:
    case 0x6E:
    case 0xA4:
    case 0xA6:
    case 0xAA:
    case 0xAC:
    case 0xAE:
      string<T>(opcode);
      break;
    case 0x80:
      group1<T>(false);
      break;
    case 0x82:
      group1<T>(true);
      break;
    case 0x84: { // TEST
      idle(1);
      const Operand it = operand();
      logic<T>(std::uint32_t{get<T>(it)} & reg<T>(it.reg));
      break;
    }
    case 0x86: { // XCHG
      idle(3);
      const Operand it = operand();
      const T value = get<T>(it);
      const T own = reg<T>(it.reg);
      set_reg<T>(it.reg, value);
      set<T>(it, own);
      break;
    }
    case 0x88: // MOV
    case 0x8A: {
      const Operand it = operand();
      if (it.mode == 3) {
        idle(1);
      }
      if ((opcode & 2) != 0) {
        set_reg<T>(it.reg, get<T>(it));
      } else {
        set<T>(it, reg<T>(it.reg));
      }
      break;
    }
    case 0xA0: {
      const std::uint16_t offset = code_word();
      set_reg<T>(kAx, read<T>(segment_or(kDs), offset));
      break;
    }
    case 0xA2: {
      const std::uint16_t offset = code_word();
      write<T>(segment_or(kDs), offset, reg<T>(kAx));
      break;
    }
    case 0xA8: // TEST
      idle(1);
      logic<T>(std::uint32_t{code<T>()} & reg<T>(kAx));
      break;
    case 0xC0:
    case 0xD0:
    case 0xD2:
      group2<T>(opcode);
      break;
    case 0xC6: {
      const Operand it = operand();
      set<T>(it, code<T>());
      break;
    }
    case 0xE4: // IN
    case 0xEC: {
      const std::uint16_t port = opcode < 0xE8 ? code_byte() : regs[kDx];
      idle(opcode < 0xE8 ? 5 : 4);
      set_reg<T>(kAx, read_port<T>(port));
      idle(1); // it reads the port a clock before it is done
      break;
    }
    case 0xE6: // OUT
    case 0xEE: {
      const std::uint16_t port = opcode < 0xE8 ? code_byte() : regs[kDx];
      idle(opcode < 0xE8 ? 6 : 4);
      write_port<T>(port, reg<T>(kAx));
      break;
    }
    case 0xF6:
      group3<T>();
      break;
    default: // FE, FF
      group4<T>();
      break;
    }
  }
  // Whether the lowest bit of an opcode tells a byte from a word.
  static constexpr bool is_sized(unsigned opcode) {
    if (opcode < 0x40) {
      return (opcode & 7) < 6;
    }
    return (opcode >= 0x6C && opcode < 0x70) || (opcode >= 0x80 && opcode < 0x8C) ||
           (opcode >= 0xA0 && opcode < 0xB0) || (opcode >= 0xC0 && opcode < 0xC2) ||
           (opcode >= 0xC6 && opcode < 0xC8) || (opcode >= 0xD0 && opcode < 0xD4) ||
           (opcode >= 0xE4 && opcode < 0xE8) || (opcode >= 0xEC && opcode < 0xF0) ||
           (opcode >= 0xF6 && opcode < 0xF8) || opcode >= 0xFE;
  }

  [[nodiscard]] bool condition(unsigned which) const {
    bool holds = false;
    const bool less = test(x86::kSign) != test(x86::kOverflow);
    switch (which >> 1 & 7) {
    case 0:
      holds = test(x86::kOverflow);
      break;
    case 1:
      holds = test(x86::kCarry);
      break;
    case 2:
      holds = test(x86::kZero);
      break;
    case 3:
      holds = test(x86::kCarry | x86::kZero);
      break;
    case 4:
      holds = test(x86::kSign);
      break;
    case 5:
      holds = test(x86::kParity);
      break;
    case 6:
      holds = less;
      break;
    default:
      holds = less || test(x86::kZero);
      break;
    }
    return holds != ((which & 1) != 0);
  }

  void execute() {
    for (opcode_ = code_byte();; opcode_ = code_byte()) {
      switch (opcode_) {
      case 0x26:
      case 0x2E:
      case 0x36:
      case 0x3E:
        prefixes_.segment = opcode_ >> 3 & 3;
        break;
      case 0xF0: // LOCK
        break;
      case 0xF2:
        prefixes_.repeat = Repeat::WhileNotZero;
        break;
      case 0xF3:
        prefixes_.repeat = Repeat::WhileZero;
        break;
      default:
        if (!is_sized(opcode_)) {
          other(opcode_);
        } else if ((opcode_ & 1) != 0) {
          sized<std::uint16_t>(opcode_);
        } else {
          sized<std::uint8_t>(opcode_);
        }
        return;
      }
      ++prefixes_.count;
    }
  }

  void put_flag(std::uint32_t flag, bool on) {
    idle(4);
    put(flag, on);
  }

  void other(unsigned opcode) {
    const std::size_t low = opcode & 7;
    if (opcode >= 0x40 && opcode < 0x50) {
      regs[low] = count<std::uint16_t>(regs[low], opcode < 0x48 ? 1 : -1);
      return;
    }
    if (opcode >= 0x50 && opcode < 0x58) { // SP as it is after
      push(low == kSp ? plus(regs[kSp], -2) : regs[low]);
      return;
    }
    if (opcode >= 0x58 && opcode < 0x60) {
      const std::uint16_t value = pop();
      regs[low] = value;
      return;
    }
    if (opcode >= 0x70 && opcode < 0x80) {
      branch(condition(opcode), 1, 2);
      return;
    }
    if (opcode > 0x90 && opcode < 0x98) {
      idle(3);
      std::swap(regs[low], regs[kAx]);
      return;
    }
    if (opcode >= 0xB0 && opcode < 0xB8) {
      const std::uint8_t value = code_byte();
      idle(1);
      set_reg<std::uint8_t>(static_cast<unsigned>(low), value);
      return;
    }
    if (opcode >= 0xB8 && opcode < 0xC0) {
      const std::uint16_t value = code_word();
      idle(1);
      regs[low] = value;
      return;
    }
    if (opcode >= 0xD8 && opcode < 0xE0) { // a coprocessor's: two bytes of nothing
      idle(1);
      code_byte();
      return;
    }
    rest(opcode);
  }

  void rest(unsigned opcode) {
    switch (opcode) {
    case 0x06:
    case 0x0E:
    case 0x16:
    case 0x1E:
      idle(1);
      push(segments[opcode >> 3]);
      break;
    case 0x07:
    case 0x17:
    case 0x1F:
      idle(2);
      segments[opcode >> 3] = pop();
      held_off_ = trap_held_off_ = opcode == 0x17;
      break;
    case 0x27:
    case 0x2F:
      idle(opcode == 0x27 ? 10 : 11);
      adjust_decimal(opcode == 0x2F);
      break;
    case 0x37:
    case 0x3F:
      adjust_ascii(opcode == 0x37 ? 1 : -1);
      break;
    case 0x60: { // PUSHA
      idle(1);
      const std::uint16_t stack = regs[kSp];
      for (std::size_t index = 0; index < regs.size(); ++index) {
        push(index == kSp ? stack : regs[index]);
      }
      break;
    }
    case 0x61: // POPA
      idle(1);
      for (std::size_t index = regs.size(); index-- > 0;) {
        const std::uint16_t value = pop();
        if (index != kSp) {
          regs[index] = value;
        }
      }
      break;
    case 0x62: { // BOUND
      idle(12);
      const Operand it = operand();
      const auto signed_of = [](std::uint16_t value) { return static_cast<std::int16_t>(value); };
      const std::int16_t least = signed_of(get<std::uint16_t>(it));
      Operand second = it;
      second.offset = plus(it.offset, 2);
      const std::int16_t most = signed_of(get<std::uint16_t>(second));
      const std::int16_t index = signed_of(regs[it.reg]);
      if (index < least || index > most) {
        idle(3);
        interrupt(kBoundVector);
      }
      break;
    }
    case 0x68:
      push(code_word());
      break;
    case 0x6A:
      push(code_signed());
      break;
    case 0x69:
    case 0x6B: { // IMUL
      idle(3);
      const Operand it = operand();
      const std::uint16_t by = opcode == 0x69 ? code_word() : code_signed();
      regs[it.reg] = static_cast<std::uint16_t>(multiply_signed<std::uint16_t>(by, get<std::uint16_t>(it)) & 0xFFFF);
      break;
    }
    case 0x8C: {
      idle(1);
      const Operand it = operand();
      set<std::uint16_t>(it, segments[it.reg & 3]);
      break;
    }
    case 0x8D: {
      idle(1);
      Operand it = operand();
      force_memory(it);
      regs[it.reg] = it.offset;
      break;
    }
    case 0x8E: {
      idle(2);
      const Operand it = operand();
      segments[it.reg & 3] = get<std::uint16_t>(it);
      held_off_ = trap_held_off_ = it.reg == kSs;
      break;
    }
    case 0x8F: {
      idle(1);
      const Operand it = operand();
      set<std::uint16_t>(it, pop());
      break;
    }
    case 0x98:
      idle(1);
      regs[kAx] = extended(static_cast<std::uint8_t>(regs[kAx] & 0xFF));
      break;
    case 0x99:
      idle(1);
      regs[kDx] = (regs[kAx] & 0x8000) != 0 ? 0xFFFF : 0;
      break;
    case 0x9A: {
      const std::uint16_t offset = code_word();
      const std::uint16_t segment = code_word();
      push(segments[kCs]);
      push(ip_);
      idle(6);
      jump_far(segment, offset);
      break;
    }
    case 0x9B: // WAIT, for nobody
      idle(10);
      break;
    case 0x9C:
      idle(1);
      push(flags_);
      break;
    case 0x9D:
      idle(2);
      load_flags(pop());
      break;
    case 0x9E:
      idle(4);
      set_flags(static_cast<std::uint16_t>((flags_ & 0xFF00) | regs[kAx] >> 8));
      break;
    case 0x9F:
      idle(2);
      set_reg<std::uint8_t>(4, static_cast<std::uint8_t>(flags_ & 0xFF));
      break;
    case 0xC2: {
      idle(4);
      const std::uint16_t drop = code_word();
      const std::uint16_t offset = pop();
      regs[kSp] = plus(regs[kSp], drop);
      jump(offset);
      break;
    }
    case 0xC3:
      idle(4);
      jump(pop());
      break;
    case 0xC4:
    case 0xC5: { // LES, LDS
      idle(4);
      Operand it = operand();
      force_memory(it);
      regs[it.reg] = read<std::uint16_t>(it.segment, it.offset);
      segments[opcode == 0xC4 ? kEs : kDs] = read<std::uint16_t>(it.segment, plus(it.offset, 2));
      break;
    }
    case 0xC8:
      enter();
      break;
    case 0xC9:
      idle(2);
      regs[kSp] = regs[kBp];
      regs[kBp] = pop();
      break;
    case 0xCA:
    case 0xCB: {
      idle(opcode == 0xCA ? 6 : 5);
      const std::uint16_t drop = opcode == 0xCA ? code_word() : std::uint16_t{0};
      const std::uint16_t offset = pop();
      const std::uint16_t segment = pop();
      regs[kSp] = plus(regs[kSp], drop);
      jump_far(segment, offset);
      break;
    }
    case 0xCC:
      idle(5);
      interrupt(kBreakVector);
      break;
    case 0xCD: {
      idle(6);
      interrupt(code_byte());
      break;
    }
    case 0xCE:
      idle(6);
      if (test(x86::kOverflow)) {
        idle(3);
        interrupt(kOverflowVector);
      }
      break;
    case 0xCF: {
      idle(6);
      const std::uint16_t offset = pop();
      const std::uint16_t segment = pop();
      load_flags(pop());
      jump_far(segment, offset);
      break;
    }
    case 0xD4: { // AAM
      idle(12);
      const unsigned by = code_byte();
      const unsigned value = regs[kAx] & 0xFF;
      clear(x86::kAuxiliary);
      if (by == 0) {
        constexpr unsigned kSmall = 0x3F;
        clear(x86::kParity | x86::kSign);
        put(x86::kZero, value <= kSmall);
        put(x86::kCarry | x86::kOverflow, mul_overflow_);
        interrupt(kDivideVector);
        break;
      }
      idle(4);
      clear(x86::kCarry | x86::kOverflow);
      regs[kAx] = static_cast<std::uint16_t>((value / by) << 8 | value % by);
      put_result<std::uint8_t>(value % by);
      break;
    }
    case 0xD5: { // AAD
      idle(6);
      const unsigned by = code_byte();
      const auto tens = static_cast<std::uint8_t>((regs[kAx] >> 8) * by & 0xFF);
      regs[kAx] = add<std::uint8_t>(tens, static_cast<std::uint8_t>(regs[kAx] & 0xFF), false);
      break;
    }
    case 0xD6: // SALC
      idle(8);
      set_reg<std::uint8_t>(kAx, test(x86::kCarry) ? 0xFF : 0);
      break;
    case 0xD7:
      idle(4);
      set_reg<std::uint8_t>(kAx, read<std::uint8_t>(segment_or(kDs), plus(regs[kBx], regs[kAx] & 0xFF)));
      break;
    case 0xE0:
      loop(!test(x86::kZero), 2);
      break;
    case 0xE1:
      loop(test(x86::kZero), 2);
      break;
    case 0xE2:
      loop(true, 1);
      break;
    case 0xE3:
      branch(regs[kCx] == 0, 1, 2);
      break;
    case 0xE8: {
      idle(2);
      const std::uint16_t by = code_word();
      push(ip_);
      jump(plus(ip_, by));
      break;
    }
    case 0xE9: {
      idle(3);
      const std::uint16_t by = code_word();
      jump(plus(ip_, by));
      break;
    }
    case 0xEA: {
      idle(6);
      const std::uint16_t offset = code_word();
      jump_far(code_word(), offset);
      break;
    }
    case 0xEB:
      branch(true, 1, 2);
      break;
    case 0xF4:
      idle(12);
      halted_ = true;
      break;
    case 0xF5:
      put_flag(x86::kCarry, !test(x86::kCarry));
      break;
    case 0xF8:
    case 0xF9:
      put_flag(x86::kCarry, opcode == 0xF9);
      break;
    case 0xFA:
      put_flag(x86::kInterrupt, false);
      break;
    case 0xFB:
      held_off_ = !test(x86::kInterrupt);
      put_flag(x86::kInterrupt, true);
      break;
    case 0xFC:
    case 0xFD:
      put_flag(x86::kDirection, opcode == 0xFD);
      break;
    default: // NOP, and what isn't there
      idle(1);
      break;
    }
  }

  Link& link_;
  std::uint16_t ip_ = 0;
  std::uint16_t flags_ = kNative | kAlwaysSet;
  Prefixes prefixes_;
  std::uint8_t opcode_ = 0;
  bool newer_ = false;
  bool halted_ = false;
  bool held_off_ = false; // interrupts, for an instruction more
  bool trap_held_off_ = false;
  bool mul_overflow_ = false;
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t queue_first_ = 0;
  std::uint8_t queue_size_ = 0;
  std::uint16_t fetch_segment_ = 0;
  std::uint16_t fetch_ip_ = 0;
  int fetch_waited_ = 0;
  std::uint64_t clocks_ = 0;
};

} // namespace vitrine::devices
