// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND BSD-3-Clause
// Copyright (c) 2004-2025 ares team, Near et al
// Copyright (c) Wilbert Pol
// Derived from: ares @ 620acad1fa ares/component/processor/tlcs900h/ (all of it), and MAME @ db241df3f0
// src/devices/cpu/tlcs900/900tbl.hxx (div8())
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

namespace vitrine::devices {

// How one address is reached: two bytes at once or one, and the clocks for each time.
struct Tlcs900Access {
  bool wide = true;
  int clocks = 2;
};

// Toshiba's TLCS-900/H, a processor of 32 bits on a bus of 16: four banks of four registers and four more, each of
// which is also two words and four bytes, and a queue that fetches ahead while an instruction is at work.
//
// `Bus` has
//   Tlcs900Access tlcs900_access(std::uint32_t address);
//   std::uint8_t tlcs900_read(std::uint32_t address);
//   void tlcs900_write(std::uint32_t address, std::uint8_t value);
//   void tlcs900_step(int clocks);  // time goes by
// with addresses of 24 bits.
template <class Bus>
class Tlcs900h {
public:
  static constexpr std::size_t kBanks = 4;
  static constexpr std::size_t kPairs = 4;    // XWA, XBC, XDE and XHL in each bank
  static constexpr std::size_t kPointers = 4; // XIX, XIY, XIZ and XSP
  static constexpr std::size_t kControls = 16;

  explicit Tlcs900h(Bus& bus) : bus_(bus) {}

  void power_on(std::uint32_t start) {
    banks_ = {};
    pointers_ = {};
    controls_ = {};
    pointers_[kXsp] = 0x100;
    flags_ = {};
    other_flags_ = {};
    bank_ = 0;
    mask_ = 7;
    halted_ = false;
    opcode_ = 0;
    ahead_ = 0;
    queue_ = {};
    queued_ = 0;
    pc_ = start;
    start_ = start;
    repeating_ = 0;
  }

  // One instruction, or one pass of a repeated one, whose clocks go through the bus.
  void step() {
    if (repeating_ != 0) {
      return go_on();
    }
    start_ = pc_;
    execute();
  }
  [[nodiscard]] bool at_instruction() const { return repeating_ == 0; }

  // Takes an interrupt: PC and SR on the stack, and on from the address at FFFF00h + `vector`.
  void interrupt(std::uint8_t vector) {
    work(34);
    push<std::uint32_t>(pc()); // a repeated instruction begins again afterwards
    push<std::uint16_t>(sr());
    jump(load(Memory<std::uint32_t>{kVectors | vector}));
    controls_[kNesting] = (controls_[kNesting] + 1) & 0xFFFF;
  }

  // One of a channel's transfers. True if that was its last.
  bool transfer(unsigned channel) {
    enum Mode : std::uint8_t { kUpTo, kDownTo, kUpFrom, kDownFrom, kFixed, kCount };
    std::uint32_t& source = controls_[channel];
    std::uint32_t& target = controls_[kTargets + channel];
    std::uint32_t& count = controls_[kCounts + channel];
    const std::uint32_t how = count >> 16;
    const unsigned mode = how >> 2 & 7;
    const unsigned size = 1U << ((how & 3) == 3 ? 2 : how & 3);
    work(6);
    if (mode <= kFixed) {
      bus_.tlcs900_step(2);
      const std::uint32_t value = read(size, source);
      bus_.tlcs900_step(4);
      write(size, target, value);
    } else {
      bus_.tlcs900_step(4);
    }
    switch (mode) {
    case kUpTo:
      target += size;
      break;
    case kDownTo:
      target -= size;
      break;
    case kUpFrom:
    case kCount:
      source += size;
      break;
    case kDownFrom:
      source -= size;
      break;
    default:
      break;
    }
    count = (count & 0xFFFF0000) | ((count - 1) & 0xFFFF);
    return (count & 0xFFFF) == 0;
  }

  [[nodiscard]] bool halted() const { return halted_; }
  void wake() { halted_ = false; }
  [[nodiscard]] unsigned mask() const { return mask_; }
  void set_mask(unsigned mask) { mask_ = static_cast<std::uint8_t>(mask & 7); }
  [[nodiscard]] std::uint32_t pc() const { return repeating_ != 0 ? start_ : pc_; }
  void set_pc(std::uint32_t pc) { jump(pc); }
  // A register by its code: E0 to FF are the present bank and the pointers.
  [[nodiscard]] std::uint32_t reg(unsigned code) const { return get<std::uint32_t>(code); }
  void set_reg(unsigned code, std::uint32_t value) { put<std::uint32_t>(code, value); }
  [[nodiscard]] std::uint16_t sr() const {
    constexpr unsigned kAlways = 0x8800; // system mode, and all of the address
    return static_cast<std::uint16_t>(kAlways | static_cast<unsigned>(mask_) << 12 | static_cast<unsigned>(bank_) << 8 |
                                      pack(flags_));
  }
  void set_sr(std::uint16_t value) {
    flags_ = unpack(static_cast<std::uint8_t>(value & 0xFF));
    bank_ = static_cast<std::uint8_t>(value >> 8 & 3);
    mask_ = static_cast<std::uint8_t>(value >> 12 & 7);
  }

  void sync_state(emu::StateArchive& archive) {
    for (auto& bank : banks_) {
      archive.sync_array("bank", std::span(bank));
    }
    archive.sync_array("pointers", std::span(pointers_));
    archive.sync_array("controls", std::span(controls_));
    archive.sync("pc", pc_);
    std::uint8_t flags = pack(flags_), others = pack(other_flags_);
    archive.sync("flags", flags);
    archive.sync("other_flags", others);
    flags_ = unpack(flags);
    other_flags_ = unpack(others);
    archive.sync("bank_number", bank_);
    archive.sync("mask", mask_);
    archive.sync("halted", halted_);
    archive.sync("opcode", opcode_);
    archive.sync("ahead", ahead_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queued", queued_);
    archive.sync("start", start_);
    archive.sync("repeating", repeating_);
  }

private:
  static constexpr std::uint32_t kVectors = 0xFFFF00;
  static constexpr std::uint32_t kAddresses = 0xFFFFFF;
  static constexpr std::size_t kXsp = 3;
  static constexpr std::size_t kTargets = 4, kCounts = 8, kNesting = 15;
  static constexpr unsigned kWa = 0xE0, kBc = 0xE4, kDe = 0xE8, kHl = 0xEC, kIx = 0xF0, kIy = 0xF4, kSp = 0xFC;
  static constexpr unsigned kA = 0xE0;

  struct Flags {
    bool carry = false;
    bool subtracted = false;
    bool overflow = false; // or an even number of ones
    bool half = false;
    bool zero = false;
    bool sign = false;
  };

  // ---- operands ----
  template <std::unsigned_integral T>
  struct Register {
    using Type = T;
    unsigned code = 0;
  };
  template <std::unsigned_integral T>
  struct Control {
    using Type = T;
    unsigned code = 0;
  };
  template <std::unsigned_integral T>
  struct Memory {
    using Type = T;
    std::uint32_t address = 0;
  };
  template <std::unsigned_integral T>
  struct Immediate {
    using Type = T;
    T value = 0;
  };

  template <class T>
  static constexpr unsigned kBits = std::numeric_limits<T>::digits;
  template <class T>
  using Double = std::conditional_t<sizeof(T) == 1, std::uint16_t, std::uint32_t>;
  template <class T>
  using Half = std::conditional_t<sizeof(T) == 4, std::uint16_t, std::uint8_t>;

  [[nodiscard]] const std::uint32_t* place(unsigned code) const {
    constexpr unsigned kBefore = 0xD0, kNow = 0xE0, kPointer = 0xF0, kNumbered = 0x40;
    const unsigned pair = code >> 2 & 3;
    if (code >= kPointer) {
      return &pointers_[pair];
    }
    if (code >= kNow) {
      return &banks_[bank_][pair];
    }
    if (code >= kBefore) {
      return &banks_[(bank_ + 3U) & 3][pair];
    }
    return code < kNumbered ? &banks_[code >> 4][pair] : nullptr;
  }
  template <class T>
  [[nodiscard]] static unsigned shift_of(unsigned code) {
    return (code & 3U & ~static_cast<unsigned>(sizeof(T) - 1)) * 8;
  }
  template <class T>
  [[nodiscard]] T get(unsigned code) const {
    const std::uint32_t* const word = place(code);
    return word != nullptr ? static_cast<T>(*word >> shift_of<T>(code)) : T{0};
  }
  template <class T>
  void put(unsigned code, T value) {
    // There is no other way in than through place(), which gives one of this object's own.
    if (auto* const word = const_cast<std::uint32_t*>(place(code)); word != nullptr) { // NOLINT
      put_part(*word, shift_of<T>(code), value);
    }
  }
  template <class T>
  static void put_part(std::uint32_t& word, unsigned shift, T value) {
    const std::uint32_t kept = ~(static_cast<std::uint32_t>(std::numeric_limits<T>::max()) << shift);
    word = (word & kept) | static_cast<std::uint32_t>(value) << shift;
  }

  template <class T>
  [[nodiscard]] T load(Register<T> from) {
    return get<T>(from.code);
  }
  template <class T>
  [[nodiscard]] T load(Immediate<T> from) {
    return from.value;
  }
  template <class T>
  [[nodiscard]] T load(Control<T> from) {
    return static_cast<T>(controls_[from.code >> 2 & (kControls - 1)] >> shift_of<T>(from.code));
  }
  template <class T>
  [[nodiscard]] T load(Memory<T> from) {
    settle();
    return static_cast<T>(read(sizeof(T), from.address));
  }
  template <class T>
  void store(Register<T> to, T value) {
    put<T>(to.code, value);
  }
  template <class T>
  void store(Control<T> to, T value) {
    const std::size_t index = to.code >> 2 & (kControls - 1);
    put_part(controls_[index], shift_of<T>(to.code), value);
    if (index == kNesting) {
      controls_[index] &= 0xFFFF;
    }
  }
  template <class T>
  void store(Memory<T> to, T value) {
    settle();
    write(sizeof(T), to.address, value);
  }

  // ---- the bus ----
  std::uint32_t read(unsigned size, std::uint32_t address) {
    const Tlcs900Access how = bus_.tlcs900_access(address & kAddresses);
    std::uint32_t value = 0;
    for (unsigned index = 0; index < size; ++index) {
      const std::uint32_t at = (address + index) & kAddresses;
      if (index == 0 || !how.wide || (at & 1) == 0) {
        bus_.tlcs900_step(how.clocks);
      }
      value |= static_cast<std::uint32_t>(bus_.tlcs900_read(at)) << (index * 8);
    }
    return value;
  }
  void write(unsigned size, std::uint32_t address, std::uint32_t value) {
    const Tlcs900Access how = bus_.tlcs900_access(address & kAddresses);
    for (unsigned index = 0; index < size; ++index) {
      const std::uint32_t at = (address + index) & kAddresses;
      if (index == 0 || !how.wide || (at & 1) == 0) {
        bus_.tlcs900_step(how.clocks);
      }
      bus_.tlcs900_write(at, static_cast<std::uint8_t>(value >> (index * 8) & 0xFF));
    }
  }

  // ---- the queue ----
  // An instruction works for so many clocks, in which the bus is free to fetch what comes next.
  void work(int clocks) {
    ahead_ += clocks;
    while (ahead_ > 0 && queued_ < kAhead) {
      const std::uint32_t address = (pc_ + queued_) & kAddresses;
      const Tlcs900Access how = bus_.tlcs900_access(address);
      if (how.clocks > ahead_) {
        break;
      }
      ahead_ -= how.clocks;
      queue_more(address, how);
    }
  }
  void queue_more(std::uint32_t address, Tlcs900Access how) {
    const unsigned size = how.wide && (address & 1) == 0 ? 2 : 1;
    const std::uint32_t value = read(size, address);
    for (unsigned index = 0; index < size; ++index) {
      queue_[queued_++] = static_cast<std::uint8_t>(value >> (index * 8) & 0xFF);
    }
  }
  // What the queue had no use for goes by before the processor wants the bus itself.
  void settle() {
    if (ahead_ > 0) {
      bus_.tlcs900_step(ahead_);
      ahead_ = 0;
    }
  }
  std::uint8_t fetch_byte() {
    work(0);
    if (queued_ == 0) {
      const std::uint32_t address = pc_ & kAddresses;
      queue_more(address, bus_.tlcs900_access(address));
    }
    const std::uint8_t value = queue_[0];
    for (std::size_t index = 1; index < queue_.size(); ++index) {
      queue_[index - 1] = queue_[index];
    }
    --queued_;
    ++pc_;
    return value;
  }
  template <class T>
  T fetch() {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < sizeof(T); ++index) {
      value |= static_cast<std::uint32_t>(fetch_byte()) << (index * 8);
    }
    return static_cast<T>(value);
  }
  std::uint32_t fetch_address() {
    const std::uint32_t low = fetch<std::uint16_t>();
    return low | static_cast<std::uint32_t>(fetch_byte()) << 16;
  }
  template <class T>
  Immediate<T> fetch_immediate() {
    return {fetch<T>()};
  }
  std::uint32_t fetch_near() { return extend(fetch<std::uint8_t>()); }
  std::uint32_t fetch_far() { return extend(fetch<std::uint16_t>()); }
  template <class T>
  [[nodiscard]] static std::uint32_t extend(T value) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::make_signed_t<T>>(value)));
  }
  void jump(std::uint32_t address) {
    pc_ = address;
    settle();
    queued_ = 0;
    repeating_ = 0;
  }

  // ---- the stack ----
  template <class T>
  void push(T value) {
    pointers_[kXsp] -= sizeof(T);
    write(sizeof(T), pointers_[kXsp], value);
  }
  template <class T>
  T pop() {
    const auto value = static_cast<T>(read(sizeof(T), pointers_[kXsp]));
    pointers_[kXsp] += sizeof(T);
    return value;
  }

  // ---- the flags ----
  static std::uint8_t pack(const Flags& flags) {
    return static_cast<std::uint8_t>((flags.carry ? 0x01 : 0) | (flags.subtracted ? 0x02 : 0) |
                                     (flags.overflow ? 0x04 : 0) | (flags.half ? 0x10 : 0) | (flags.zero ? 0x40 : 0) |
                                     (flags.sign ? 0x80 : 0));
  }
  static Flags unpack(std::uint8_t value) {
    return {(value & 0x01) != 0, (value & 0x02) != 0, (value & 0x04) != 0,
            (value & 0x10) != 0, (value & 0x40) != 0, (value & 0x80) != 0};
  }
  [[nodiscard]] bool condition(unsigned code) const {
    const bool less = flags_.sign != flags_.overflow;
    bool met = false;
    switch (code & 7) {
    case 1:
      met = less;
      break;
    case 2:
      met = flags_.zero || less;
      break;
    case 3:
      met = flags_.carry || flags_.zero;
      break;
    case 4:
      met = flags_.overflow;
      break;
    case 5:
      met = flags_.sign;
      break;
    case 6:
      met = flags_.zero;
      break;
    case 7:
      met = flags_.carry;
      break;
    default:
      break;
    }
    return met != ((code & 8) != 0);
  }
  template <class T>
  [[nodiscard]] static bool top(T value) {
    return (value >> (kBits<T> - 1) & 1) != 0;
  }
  template <class T>
  [[nodiscard]] static bool even(T value) {
    return sizeof(T) < 4 && (std::popcount(value) & 1) == 0; // it isn't known what a long one gives
  }
  template <class T>
  void look_at(T result) {
    flags_.zero = result == 0;
    flags_.sign = top(result);
  }

  // It isn't known what a long one does to the half carry.
  template <class T>
  void note(T result, bool carry, bool subtracted, bool overflow, bool half) {
    flags_.carry = carry;
    flags_.subtracted = subtracted;
    flags_.overflow = overflow;
    flags_.half = sizeof(T) < 4 && half;
    look_at(result);
  }

  // ---- the arithmetic ----
  template <class T>
  T add(T target, T source, bool carry) {
    const auto result = static_cast<T>(target + source + (carry ? 1 : 0));
    const auto carries = static_cast<T>(target ^ source ^ result);
    const auto overflow = static_cast<T>((target ^ result) & (source ^ result));
    note(result, top(static_cast<T>(carries ^ overflow)), false, top(overflow), (carries & 0x10) != 0);
    return result;
  }
  template <class T>
  T subtract(T target, T source, bool carry) {
    const auto result = static_cast<T>(target - source - (carry ? 1 : 0));
    const auto carries = static_cast<T>(target ^ source ^ result);
    const auto overflow = static_cast<T>((target ^ result) & (source ^ target));
    note(result, top(static_cast<T>(carries ^ overflow)), true, top(overflow), (carries & 0x10) != 0);
    return result;
  }
  template <class T>
  T logic(T result, bool half) {
    note(result, false, false, even(result), half);
    return result;
  }
  // The eight of the usual order: ADD, ADC, SUB, SBC, AND, XOR, OR and CP.
  template <class T, class Target, class Source>
  void calculate(unsigned which, Target target, Source source) {
    const T left = load(target);
    const T right = load(source);
    switch (which & 7) {
    case 0:
      return store(target, add(left, right, false));
    case 1:
      return store(target, add(left, right, flags_.carry));
    case 2:
      return store(target, subtract(left, right, false));
    case 3:
      return store(target, subtract(left, right, flags_.carry));
    case 4:
      return store(target, logic(static_cast<T>(left & right), true));
    case 5:
      return store(target, logic(static_cast<T>(left ^ right), false));
    case 6:
      return store(target, logic(static_cast<T>(left | right), false));
    default:
      static_cast<void>(subtract(left, right, false));
    }
  }
  // INC and DEC by one to eight. In a register of more than a byte the flags stay.
  template <class T, class Target>
  void count(Target target, unsigned number, bool down) {
    const auto by = static_cast<T>((number & 7) == 0 ? 8 : number & 7);
    const Flags before = flags_;
    const T value = load(target);
    store(target, down ? subtract(value, by, false) : add(value, by, false));
    if constexpr (std::is_same_v<Target, Register<T>> && sizeof(T) > 1) {
      flags_ = before;
    } else {
      flags_.carry = before.carry;
    }
  }
  // The eight of the usual order: RLC, RRC, RL, RR, SLA, SRA, SLL and SRL.
  template <class T, class Target>
  void rotate(unsigned which, Target target, unsigned by) {
    constexpr unsigned kTop = kBits<T> - 1;
    T value = load(target);
    const unsigned places = (by & 15) == 0 ? 16 : by & 15;
    work(static_cast<int>(places >> 2 << 1));
    for (unsigned index = 0; index < places; ++index) {
      const bool right = (which & 1) != 0;
      const bool out = right ? (value & 1) != 0 : top(value);
      bool in = false;
      switch (which & 7) {
      case 0:
      case 1:
        in = out;
        break;
      case 2:
      case 3:
        in = flags_.carry;
        break;
      case 5:
        in = top(value);
        break;
      default:
        break;
      }
      const T entering = in ? T{1} : T{0};
      value = right ? static_cast<T>(value >> 1 | entering << kTop) : static_cast<T>(value << 1 | entering);
      flags_.carry = out;
    }
    flags_.subtracted = false;
    flags_.half = false;
    flags_.overflow = even(value);
    look_at(value);
    store(target, value);
  }

  // Both in a register of twice the size: how often, and above it what is left.
  template <class T>
  void divide(unsigned code, T divisor) {
    using Wide = Double<T>;
    constexpr unsigned kHalfBits = kBits<T>;
    constexpr std::uint32_t kMost = std::numeric_limits<T>::max();
    const auto dividend = get<Wide>(code);
    std::uint32_t quotient = static_cast<T>(~(dividend >> kHalfBits));
    std::uint32_t rest = static_cast<T>(dividend);
    flags_.overflow = true;
    if (divisor != 0) {
      const std::uint32_t limit = sizeof(T) == 1 ? 0x200U * divisor : 0;
      if (sizeof(T) == 1 && dividend >= limit) { // its own way of being wrong
        const std::uint32_t range = 0x100U - divisor;
        quotient = 0x1FF - (dividend - limit) / range;
        rest = (dividend - limit) % range + divisor;
      } else {
        quotient = static_cast<std::uint32_t>(dividend) / divisor;
        rest = static_cast<std::uint32_t>(dividend) % divisor;
      }
      flags_.overflow = quotient > kMost;
    }
    put<Wide>(code, static_cast<Wide>((rest & kMost) << kHalfBits | (quotient & kMost)));
  }
  template <class T>
  void divide_signed(unsigned code, T divisor) {
    using Wide = Double<T>;
    using Signed = std::make_signed_t<T>;
    constexpr unsigned kHalfBits = kBits<T>;
    constexpr std::uint32_t kMost = std::numeric_limits<T>::max();
    const auto dividend = get<Wide>(code);
    std::uint32_t quotient = static_cast<T>(~(dividend >> kHalfBits));
    std::uint32_t rest = static_cast<T>(dividend);
    flags_.overflow = true;
    if (divisor != 0) {
      const std::int64_t left = static_cast<std::make_signed_t<Wide>>(dividend);
      const std::int64_t right = static_cast<Signed>(divisor);
      const std::int64_t times = left / right;
      quotient = static_cast<std::uint32_t>(times & 0xFFFFFFFF);
      rest = static_cast<std::uint32_t>(left % right & 0xFFFFFFFF);
      flags_.overflow = times > std::numeric_limits<Signed>::max() || times < std::numeric_limits<Signed>::min();
    }
    put<Wide>(code, static_cast<Wide>((rest & kMost) << kHalfBits | (quotient & kMost)));
  }
  template <class T>
  void multiply(unsigned code, T by) {
    put<Double<T>>(code, static_cast<Double<T>>(static_cast<std::uint32_t>(get<T>(code)) * by));
  }
  template <class T>
  void multiply_signed(unsigned code, T by) {
    put<Double<T>>(code, static_cast<Double<T>>(extend(get<T>(code)) * extend(by)));
  }

  void adjust_decimal(Register<std::uint8_t> target) {
    const std::uint8_t before = load(target);
    unsigned by = 0;
    // The low digit is judged after the high one's part is in, which doesn't change it.
    if (flags_.carry || before > 0x99) {
      by += 0x60;
    }
    if (flags_.half || (before & 15) > 9) {
      by += 0x06;
    }
    const auto value = static_cast<std::uint8_t>((flags_.subtracted ? before - by : before + by) & 0xFF);
    flags_.carry = flags_.carry || (flags_.subtracted ? value > before : value < before);
    flags_.overflow = even(value);
    flags_.half = ((value ^ before) & 0x10) != 0;
    look_at(value);
    store(target, value);
  }

  // ---- single bits ----
  // ANDCF, ORCF, XORCF, LDCF and STCF. In a byte the numbers 8 to 15 do nothing.
  template <class T, class Target>
  void carry_bit(unsigned which, Target target, unsigned number) {
    enum Which : std::uint8_t { kAnd, kOr, kXor, kLoad, kStore };
    if (sizeof(T) == 1 && (number & 8) != 0) {
      return;
    }
    const auto bit = static_cast<T>(T{1} << (number & (kBits<T> - 1)));
    const T value = load(target);
    const bool set = (value & bit) != 0;
    switch (which & 7) {
    case kAnd:
      flags_.carry = flags_.carry && set;
      break;
    case kOr:
      flags_.carry = flags_.carry || set;
      break;
    case kXor:
      flags_.carry = flags_.carry != set;
      break;
    case kLoad:
      flags_.carry = set;
      break;
    default:
      store(target, static_cast<T>(flags_.carry ? value | bit : value & ~bit));
    }
  }
  // RES, SET, CHG, BIT and TSET.
  template <class T, class Target>
  void change_bit(unsigned which, Target target, unsigned number) {
    enum Which : std::uint8_t { kReset, kSet, kChange, kTest, kTestAndSet };
    const bool beyond = number >= kBits<T>;
    const auto bit = static_cast<T>(T{1} << (number & (kBits<T> - 1)));
    const T value = load(target);
    switch (which) {
    case kReset:
      return store(target, static_cast<T>(value & ~bit));
    case kSet:
      return store(target, static_cast<T>(value | bit));
    case kChange:
      return store(target, static_cast<T>(value ^ bit));
    default:
      break;
    }
    flags_.subtracted = false;
    flags_.overflow = false; // it isn't known what these two are
    flags_.sign = false;
    flags_.half = true;
    flags_.zero = (value & bit) == 0 || (which == kTest && beyond);
    if (which == kTestAndSet) {
      store(target, static_cast<T>(value | bit));
    }
  }

  // ---- blocks ----
  template <class T>
  void copy_one(unsigned to, unsigned from, bool down) {
    const std::uint32_t by = down ? 0U - static_cast<std::uint32_t>(sizeof(T)) : static_cast<std::uint32_t>(sizeof(T));
    const T value = load(Memory<T>{reg(from)});
    store(Memory<T>{reg(to)}, value);
    set_reg(from, reg(from) + by);
    set_reg(to, reg(to) + by);
    flags_.subtracted = false;
    flags_.half = false;
    flags_.overflow = count_block();
  }
  template <class T>
  void compare_one(unsigned from, bool down) {
    const std::uint32_t by = down ? 0U - static_cast<std::uint32_t>(sizeof(T)) : static_cast<std::uint32_t>(sizeof(T));
    const bool carry = flags_.carry;
    const T mine = get<T>(kWa);
    static_cast<void>(subtract(mine, load(Memory<T>{reg(from)}), false));
    flags_.carry = carry;
    set_reg(from, reg(from) + by);
    flags_.overflow = count_block();
  }
  bool count_block() {
    put<std::uint16_t>(kBc, static_cast<std::uint16_t>(get<std::uint16_t>(kBc) - 1));
    return get<std::uint16_t>(kBc) != 0;
  }

  // ---- the codes ----
  template <class T>
  [[nodiscard]] static unsigned short_code(unsigned number) {
    constexpr std::array<std::uint8_t, 8> kBytes = {0xE1, 0xE0, 0xE5, 0xE4, 0xE9, 0xE8, 0xED, 0xEC}; // W A B C D E H L
    return sizeof(T) == 1 ? kBytes[number & 7] : kWa + (number & 7) * 4;
  }
  template <class T>
  [[nodiscard]] static Register<T> short_register(unsigned number) {
    return {short_code<T>(number)};
  }
  template <class T>
  [[nodiscard]] static constexpr int by_size(int byte, int word, int wide) {
    return sizeof(T) == 1 ? byte : sizeof(T) == 2 ? word : wide;
  }

  // What isn't an instruction is taken as SWI 2.
  void undefined() { interrupt(2 << 2); }

  void execute() {
    opcode_ = fetch_byte();
    const unsigned low = opcode_ & 7;
    switch (opcode_ >> 3) {
    case 0x20 >> 3: { // LD R,n
      const auto value = fetch_immediate<std::uint8_t>();
      work(4);
      return store(short_register<std::uint8_t>(low), value.value);
    }
    case 0x28 >> 3: // PUSH RR
      work(4);
      return push(load(short_register<std::uint16_t>(low)));
    case 0x30 >> 3: { // LD RR,nn
      const auto value = fetch_immediate<std::uint16_t>();
      work(6);
      return store(short_register<std::uint16_t>(low), value.value);
    }
    case 0x38 >> 3: // PUSH XRR
      work(6);
      return push(load(short_register<std::uint32_t>(low)));
    case 0x40 >> 3: { // LD XRR,nnnn
      const auto value = fetch_immediate<std::uint32_t>();
      work(10);
      return store(short_register<std::uint32_t>(low), value.value);
    }
    case 0x48 >> 3: // POP RR
      work(6);
      return store(short_register<std::uint16_t>(low), pop<std::uint16_t>());
    case 0x58 >> 3: // POP XRR
      work(8);
      return store(short_register<std::uint32_t>(low), pop<std::uint32_t>());
    case 0x60 >> 3:
    case 0x68 >> 3: // JR cc,d
      return branch(fetch_near());
    case 0x70 >> 3:
    case 0x78 >> 3: // JRL cc,dd
      return branch(fetch_far());
    case 0xF8 >> 3: // SWI n
      return interrupt(static_cast<std::uint8_t>(low << 2));
    default:
      break;
    }
    if (opcode_ < 0x20) {
      return execute_low();
    }
    if (opcode_ < 0x80) {
      return undefined();
    }
    execute_long();
  }
  void branch(std::uint32_t by) {
    work(4);
    if (condition(opcode_)) {
      work(4);
      jump(pc_ + by);
      work(2);
    }
  }

  void execute_low() {
    switch (opcode_) {
    case 0x00: // NOP
      return work(4);
    case 0x02: // PUSH SR
      work(4);
      return push(sr());
    case 0x03: // POP SR
      work(6);
      return set_sr(pop<std::uint16_t>());
    case 0x05: // HALT
      work(12);
      halted_ = true;
      return;
    case 0x06: { // EI n, or DI
      const unsigned level = fetch_byte() & 7;
      work(level == 7 ? 8 : 6);
      return set_mask(level);
    }
    case 0x07: // RETI
      work(18);
      set_sr(pop<std::uint16_t>());
      jump(pop<std::uint32_t>());
      controls_[kNesting] = (controls_[kNesting] - 1) & 0xFFFF;
      return work(2);
    case 0x08: { // LD (n),n
      const std::uint32_t address = fetch_byte();
      const auto value = fetch<std::uint8_t>();
      work(8);
      return store(Memory<std::uint8_t>{address}, value);
    }
    case 0x09: { // PUSH n
      const auto value = fetch<std::uint8_t>();
      work(6);
      return push(value);
    }
    case 0x0A: { // LDW (n),nn
      const std::uint32_t address = fetch_byte();
      const auto value = fetch<std::uint16_t>();
      work(10);
      return store(Memory<std::uint16_t>{address}, value);
    }
    case 0x0B: { // PUSHW nn
      const auto value = fetch<std::uint16_t>();
      work(8);
      return push(value);
    }
    case 0x0C: // INCF
    case 0x0D: // DECF
      work(4);
      bank_ = static_cast<std::uint8_t>((opcode_ == 0x0C ? bank_ + 1 : bank_ + 3) & 3);
      return;
    case 0x0E: // RET
      work(14);
      jump(pop<std::uint32_t>());
      return work(2);
    case 0x0F: { // RETD dd
      const std::uint32_t by = fetch_far();
      work(18);
      jump(pop<std::uint32_t>());
      pointers_[kXsp] += by;
      return work(2);
    }
    case 0x10: // RCF
    case 0x11: // SCF
      return set_carry(opcode_ == 0x11);
    case 0x12: // CCF
      return set_carry(!flags_.carry);
    case 0x13: // ZCF
      return set_carry(!flags_.zero);
    case 0x14: // PUSH A
      work(4);
      return push(get<std::uint8_t>(kA));
    case 0x15: // POP A
      work(6);
      return put<std::uint8_t>(kA, pop<std::uint8_t>());
    case 0x16: { // EX F,F'
      work(4);
      const Flags now = flags_;
      flags_ = other_flags_;
      other_flags_ = now;
      return;
    }
    case 0x17: // LDF n
      bank_ = fetch_byte() & 3;
      return work(4);
    case 0x18: // PUSH F
      work(4);
      return push(pack(flags_));
    case 0x19: // POP F
      work(6);
      flags_ = unpack(pop<std::uint8_t>());
      return;
    case 0x1A:   // JP nn
    case 0x1B: { // JP nnn
      const std::uint32_t address = opcode_ == 0x1A ? fetch<std::uint16_t>() : fetch_address();
      work(8);
      jump(address);
      return work(2);
    }
    case 0x1C:   // CALL nn
    case 0x1D: { // CALL nnn
      const std::uint32_t address = opcode_ == 0x1C ? fetch<std::uint16_t>() : fetch_address();
      return call(opcode_ == 0x1C ? 14 : 16, address);
    }
    case 0x1E: { // CALR dd
      const std::uint32_t by = fetch_far();
      return call(16, pc_ + by);
    }
    default:
      return undefined();
    }
  }
  void set_carry(bool carry) {
    work(4);
    flags_.carry = carry;
    flags_.subtracted = false;
    flags_.half = false;
  }
  void call(int clocks, std::uint32_t address) {
    work(clocks);
    push<std::uint32_t>(pc_);
    jump(address);
    work(2);
  }

  // From 80h the first byte, with what follows it, says where one operand is, and the next one what to do with it.
  void execute_long() {
    const unsigned size = opcode_ >> 4 & 3;
    const unsigned low = opcode_ & 7;
    const bool register_form = opcode_ >= 0xC0 && (opcode_ & 8) != 0;
    if (register_form || (opcode_ & 0xC7) == 0xC7) {
      if (size == 3) {
        return load_extended();
      }
      unsigned code = 0;
      if (!register_form) {
        code = fetch_byte();
        work(2);
      }
      switch (size) {
      case 0:
        return with_register<std::uint8_t>({register_form ? short_code<std::uint8_t>(low) : code});
      case 1:
        return with_register<std::uint16_t>({register_form ? short_code<std::uint16_t>(low) : code});
      default:
        return with_register<std::uint32_t>({register_form ? short_code<std::uint32_t>(low) : code});
      }
    }
    std::uint32_t address = 0;
    if (opcode_ < 0xC0) {
      address = reg(short_code<std::uint32_t>(low));
      if ((opcode_ & 8) != 0) {
        address += fetch_near();
        work(2);
      }
    } else if (!fetch_place(low, address)) {
      return;
    }
    switch (size) {
    case 0:
      return with_source<std::uint8_t>({address});
    case 1:
      return with_source<std::uint16_t>({address});
    case 2:
      return with_source<std::uint32_t>({address});
    default:
      return with_target(address);
    }
  }
  // False if that was no operand, and the instruction is done with.
  bool fetch_place(unsigned mode, std::uint32_t& address) {
    switch (mode) {
    case 0:
      address = fetch_byte();
      work(2);
      return true;
    case 1:
      address = fetch<std::uint16_t>();
      work(4);
      return true;
    case 2:
      address = fetch_address();
      work(6);
      return true;
    case 3:
      return fetch_indexed(address);
    case 4:
    case 5: { // before it goes down, or after which it goes up
      constexpr std::array<std::uint8_t, 4> kSteps = {1, 2, 4, 0};
      const unsigned code = fetch_byte();
      const std::uint32_t by = kSteps[code & 3];
      work(2);
      address = reg(code);
      if (mode == 4) {
        address -= by;
      }
      set_reg(code, mode == 4 ? address : address + by);
      return true;
    }
    default:
      undefined();
      return false;
    }
  }
  bool fetch_indexed(std::uint32_t& address) {
    constexpr unsigned kByByte = 0x03, kByWord = 0x07, kFromHere = 0x13;
    const unsigned how = fetch_byte();
    if ((how & 3) == 0) {
      address = reg(how);
      work(2);
      return true;
    }
    if ((how & 3) == 1) {
      address = reg(how);
      address += fetch_far();
      work(6);
      return true;
    }
    if (how == kByByte || how == kByWord) {
      address = reg(fetch_byte());
      const unsigned index = fetch_byte();
      address += how == kByByte ? extend(get<std::uint8_t>(index)) : extend(get<std::uint16_t>(index));
      work(6);
      return true;
    }
    if (how == kFromHere && opcode_ == 0xF3) { // LDAR
      const std::uint32_t by = fetch_far();
      const std::uint32_t here = pc_ + by;
      const unsigned what = fetch_byte();
      if ((what & 0xE8) == 0x20) {
        work(14);
        if ((what & 0x10) == 0) {
          put<std::uint16_t>(short_code<std::uint16_t>(what), static_cast<std::uint16_t>(here & 0xFFFF));
        } else {
          put<std::uint32_t>(short_code<std::uint32_t>(what), here);
        }
        return false;
      }
    }
    undefined();
    return false;
  }
  void load_extended() { // LDX (n),n
    static_cast<void>(fetch_byte());
    const std::uint32_t address = fetch_byte();
    static_cast<void>(fetch_byte());
    const auto value = fetch<std::uint8_t>();
    static_cast<void>(fetch_byte());
    work(14);
    store(Memory<std::uint8_t>{address}, value);
  }

  // ---- with a register ----
  template <class T>
  void with_register(Register<T> target) {
    constexpr bool kByte = sizeof(T) == 1, kWord = sizeof(T) == 2, kLong = sizeof(T) == 4;
    const unsigned what = fetch_byte();
    const Register<T> other = short_register<T>(what);
    const int with_value = by_size<T>(6, 8, 12);
    if (what >= 0x80) {
      return with_register_later(target, what);
    }
    if (what >= 0x70) { // SCC cc,r
      if constexpr (!kLong) {
        work(4);
        return store(target, static_cast<T>(condition(what) ? 1 : 0));
      } else {
        return undefined();
      }
    }
    if (what >= 0x60) { // INC and DEC
      work(4);
      return count<T>(target, what, (what & 8) != 0);
    }
    if (what >= 0x40) {
      if constexpr (!kLong) {
        const T by = load(target);
        switch (what >> 3 & 3) {
        case 0:
          work(kByte ? 22 : 28);
          return multiply<T>(other.code, by);
        case 1:
          work(kByte ? 18 : 24);
          return multiply_signed<T>(other.code, by);
        case 2:
          work(kByte ? 30 : 46);
          return divide<T>(other.code, by);
        default:
          work(kByte ? 36 : 52);
          return divide_signed<T>(other.code, by);
        }
      } else {
        return undefined();
      }
    }
    switch (what) {
    case 0x03: { // LD r,#
      const T value = fetch<T>();
      work(with_value);
      return store(target, value);
    }
    case 0x04: // PUSH r
      work(by_size<T>(6, 6, 8));
      return push(load(target));
    case 0x05: // POP r
      work(by_size<T>(8, 8, 12));
      return store(target, pop<T>());
    case 0x2E: { // LDC cr,r
      const unsigned control = fetch_byte();
      work(6);
      return store(Control<T>{control}, load(target));
    }
    case 0x2F: { // LDC r,cr
      const unsigned control = fetch_byte();
      work(6);
      return store(target, load(Control<T>{control}));
    }
    default:
      break;
    }
    if constexpr (!kLong) {
      switch (what) {
      case 0x06: // CPL r
        work(4);
        store(target, static_cast<T>(~load(target)));
        flags_.subtracted = true;
        flags_.half = true;
        return;
      case 0x07: // NEG r
        work(4);
        return store(target, subtract(T{0}, load(target), false));
      case 0x08: { // MUL rr,#
        const T by = fetch<T>();
        work(kByte ? 24 : 30);
        return multiply<T>(target.code, by);
      }
      case 0x09: { // MULS rr,#
        const T by = fetch<T>();
        work(kByte ? 20 : 26);
        return multiply_signed<T>(target.code, by);
      }
      case 0x0A: { // DIV rr,#
        const T by = fetch<T>();
        work(kByte ? 30 : 46);
        return divide<T>(target.code, by);
      }
      case 0x0B: { // DIVS rr,#
        const T by = fetch<T>();
        work(kByte ? 36 : 52);
        return divide_signed<T>(target.code, by);
      }
      case 0x1C: { // DJNZ r,d
        const std::uint32_t by = fetch_near();
        work(8);
        const auto left = static_cast<T>(load(target) - 1);
        store(target, left);
        if (left != 0) {
          work(2);
          jump(pc_ + by);
          work(2);
        }
        return;
      }
      case 0x20:
      case 0x21:
      case 0x22:
      case 0x23:
      case 0x24: { // ANDCF, ORCF, XORCF, LDCF and STCF #,r
        const unsigned number = fetch_byte();
        work(6);
        return carry_bit<T>(what & 7, target, number);
      }
      case 0x28:
      case 0x29:
      case 0x2A:
      case 0x2B:
      case 0x2C: // the same with the number in A
        work(6);
        return carry_bit<T>(what & 7, target, get<std::uint8_t>(kA));
      case 0x30:
      case 0x31:
      case 0x32:
      case 0x33:
      case 0x34: { // RES, SET, CHG, BIT and TSET #,r
        const unsigned number = fetch_byte();
        const bool test = (what & 7) == 3;
        work((what & 7) == 4 ? 8 : 6);
        return change_bit<T>(what & 7, target, test ? number & 15 : number & (kBits<T> - 1));
      }
      default:
        break;
      }
    }
    if constexpr (kByte) {
      if (what == 0x10) { // DAA r
        work(8);
        return adjust_decimal(target);
      }
    } else {
      switch (what) {
      case 0x12: // EXTZ r
        work(6);
        return store(target, static_cast<T>(get<Half<T>>(target.code & ~1U)));
      case 0x13: // EXTS r
        work(6);
        return store(target, static_cast<T>(extend(get<Half<T>>(target.code & ~1U))));
      case 0x14: { // PAA r
        work(8);
        const T value = load(target);
        return store(target, static_cast<T>(value + (value & 1)));
      }
      default:
        break;
      }
    }
    if constexpr (kWord) {
      with_word(target, what);
    } else {
      with_byte_or_long(target, what);
    }
  }
  template <class T>
  void with_byte_or_long(Register<T> target, unsigned what) {
    if constexpr (sizeof(T) == 4) {
      if (what == 0x0C) { // LINK r,dd
        const std::uint32_t by = fetch_far();
        work(12);
        push(load(target));
        store(target, pointers_[kXsp]);
        pointers_[kXsp] += by;
        return;
      }
      if (what == 0x0D) { // UNLK r
        work(10);
        pointers_[kXsp] = load(target);
        return store(target, pop<std::uint32_t>());
      }
    }
    undefined();
  }
  void with_word(Register<std::uint16_t> target, unsigned what) {
    const std::uint16_t value = load(target);
    switch (what) {
    case 0x0E: // BS1F A,r
    case 0x0F: // BS1B A,r
      work(6);
      flags_.overflow = value == 0;
      if (value != 0) {
        put<std::uint8_t>(
            kA, static_cast<std::uint8_t>(what == 0x0E ? std::countr_zero(value) : 15 - std::countl_zero(value)));
      }
      return;
    case 0x16: { // MIRR r
      work(6);
      unsigned turned = 0;
      for (unsigned bit = 0; bit < 16; ++bit) {
        turned = turned << 1 | (value >> bit & 1U);
      }
      return store(target, static_cast<std::uint16_t>(turned));
    }
    case 0x19: { // MULA rr
      work(38);
      const auto left = load(Memory<std::uint16_t>{reg(kDe)});
      const auto right = load(Memory<std::uint16_t>{reg(kHl)});
      const std::uint32_t product = extend(left) * extend(right);
      const std::uint32_t before = reg(target.code);
      const std::uint32_t sum = before + product;
      set_reg(target.code, sum);
      set_reg(kHl, reg(kHl) - 2);
      flags_.overflow = top((product ^ sum) & (before ^ sum));
      return look_at(sum);
    }
    case 0x38:
    case 0x39:
    case 0x3A: { // MINC1, MINC2 and MINC4 #,r
      const auto within = fetch<std::uint16_t>();
      work(10);
      return store(
          target, static_cast<std::uint16_t>((value & within) == within ? value - within : value + (1U << (what & 3))));
    }
    case 0x3C:
    case 0x3D:
    case 0x3E: { // MDEC1, MDEC2 and MDEC4 #,r
      const auto within = fetch<std::uint16_t>();
      const unsigned by = 1U << (what & 3);
      work(8);
      return store(target, static_cast<std::uint16_t>((value & within) == 0 ? value + within : value - by));
    }
    default:
      return undefined();
    }
  }
  template <class T>
  void with_register_later(Register<T> target, unsigned what) {
    const Register<T> other = short_register<T>(what);
    if (what >= 0xE8 && (what & 0x18) != 0x10) { // rotations by a number or by A
      const bool by_a = what >= 0xF8;
      const unsigned by = by_a ? get<std::uint8_t>(kA) : fetch_byte();
      work(6);
      return rotate<T>(what & 7, target, by);
    }
    if (what >= 0xC8 && what < 0xD0) {
      const auto value = fetch_immediate<T>();
      work(by_size<T>(6, 8, 12));
      return calculate<T>(what & 7, target, value);
    }
    if ((what & 8) == 0) {
      work(4);
      return calculate<T>(what >> 4 & 7, other, target);
    }
    const auto small = static_cast<T>(what & 7);
    switch (what >> 4) {
    case 0x8: // LD R,r
      work(4);
      return store(other, load(target));
    case 0x9: // LD r,R
      work(4);
      return store(target, load(other));
    case 0xA: // LD r,#3
      work(4);
      return store(target, small);
    case 0xB: // EX R,r
      if constexpr (sizeof(T) < 4) {
        work(6);
        const T value = load(other);
        store(other, load(target));
        return store(target, value);
      }
      break;
    default: // CP r,#3
      if constexpr (sizeof(T) < 4) {
        work(4);
        static_cast<void>(subtract(load(target), small, false));
        return;
      }
    }
    undefined();
  }

  // ---- from memory ----
  template <class T>
  void with_source(Memory<T> source) {
    constexpr bool kByte = sizeof(T) == 1, kLong = sizeof(T) == 4;
    const unsigned what = fetch_byte();
    const Register<T> other = short_register<T>(what);
    if (what >= 0x80) { // the eight, with either as the target
      const bool to_memory = (what & 8) != 0;
      const unsigned which = what >> 4 & 7;
      if (to_memory) {
        work(which == 7 ? by_size<T>(6, 6, 8) : by_size<T>(8, 8, 12));
        return calculate<T>(which, source, other);
      }
      work(by_size<T>(6, 6, 8));
      return calculate<T>(which, other, source);
    }
    if ((what & 0xF8) == 0x20) { // LD R,(m)
      work(by_size<T>(6, 6, 8));
      return store(other, load(source));
    }
    if constexpr (!kLong) {
      switch (what >> 3) {
      case 0x10 >> 3: // LDI, LDIR, LDD, LDDR, CPI, CPIR, CPD and CPDR
        return blocks<T>(what);
      case 0x30 >> 3: { // EX (m),R
        work(8);
        const T value = load(source);
        store(source, load(other));
        return store(other, value);
      }
      case 0x38 >> 3: { // the eight, with a number
        const auto value = fetch_immediate<T>();
        work((kByte ? 10 : 12) - ((what & 7) == 7 ? 2 : 0));
        return calculate<T>(what & 7, source, value);
      }
      case 0x40 >> 3: // MUL RR,(m)
        work(kByte ? 24 : 30);
        return multiply<T>(other.code, load(source));
      case 0x48 >> 3: // MULS RR,(m)
        work(kByte ? 20 : 26);
        return multiply_signed<T>(other.code, load(source));
      case 0x50 >> 3: // DIV RR,(m)
        work(kByte ? 30 : 46);
        return divide<T>(other.code, load(source));
      case 0x58 >> 3: // DIVS RR,(m)
        work(kByte ? 36 : 52);
        return divide_signed<T>(other.code, load(source));
      case 0x60 >> 3:
      case 0x68 >> 3: // INC and DEC #3,(m)
        work(8);
        return count<T>(source, what, (what & 8) != 0);
      case 0x78 >> 3: // rotations by one
        work(8);
        return rotate<T>(what & 7, source, 1);
      default:
        break;
      }
      if (what == 0x04) { // PUSH (m)
        work(8);
        const T value = load(source);
        return push(value);
      }
      if (what == 0x19) { // LD (nn),(m)
        const std::uint32_t to = fetch<std::uint16_t>();
        work(12);
        const T value = load(source);
        return store(Memory<T>{to}, value);
      }
    }
    if constexpr (kByte) {
      if (what == 0x06 || what == 0x07) { // RLD and RRD A,(m)
        return rotate_digits(source, what == 0x07);
      }
    }
    undefined();
  }
  void rotate_digits(Memory<std::uint8_t> source, bool right) {
    work(24);
    const unsigned mine = get<std::uint8_t>(kA);
    const unsigned value = load(source);
    const unsigned mine_now = (mine & 0xF0) | (right ? value & 15 : value >> 4);
    const unsigned value_now = right ? (mine & 15) << 4 | value >> 4 : (value & 15) << 4 | (mine & 15);
    const auto result = static_cast<std::uint8_t>(mine_now);
    put<std::uint8_t>(kA, result);
    store(source, static_cast<std::uint8_t>(value_now));
    flags_.subtracted = false;
    flags_.half = false;
    flags_.overflow = even(result);
    look_at(result);
  }
  template <class T>
  void blocks(unsigned what) {
    const bool repeats = (what & 1) != 0;
    const bool compares = (what & 4) != 0;
    if (repeats) {
      work(2);
      return pass<T>(what);
    }
    work(compares ? 10 : 12);
    one_of_block<T>(what);
  }
  // Between the passes of a repeated one, the processor looks at the interrupts.
  template <class T>
  void pass(unsigned what) {
    work(14);
    one_of_block<T>(what);
    const bool found = (what & 4) != 0 && flags_.zero;
    repeating_ = flags_.overflow && !found ? static_cast<std::uint8_t>(what) : std::uint8_t{0};
  }
  template <class T>
  void one_of_block(unsigned what) {
    const bool down = (what & 2) != 0;
    if ((what & 4) != 0) {
      return compare_one<T>(short_code<std::uint32_t>(opcode_), down);
    }
    const bool indexes = (opcode_ & 7) == 5;
    copy_one<T>(indexes ? kIx : kDe, indexes ? kIy : kHl, down);
  }
  void go_on() {
    if ((opcode_ & 0x30) == 0) {
      pass<std::uint8_t>(repeating_);
    } else {
      pass<std::uint16_t>(repeating_);
    }
  }

  // ---- to memory, or to where that is ----
  void with_target(std::uint32_t address) {
    const unsigned what = fetch_byte();
    const Memory<std::uint8_t> byte{address};
    const Memory<std::uint16_t> word{address};
    if (what >= 0xD0) {
      const bool met = condition(what);
      if (what < 0xE0) { // JP cc,m
        work(8);
        if (met) {
          work(4);
          jump(address);
          work(2);
        }
        return;
      }
      if (!met) {
        return work(8);
      }
      if (what < 0xF0) { // CALL cc,m
        return call(20, address);
      }
      work(20); // RET cc
      jump(pop<std::uint32_t>());
      return work(2);
    }
    if (what >= 0xA8) { // TSET, RES, SET, CHG and BIT #3,(m)
      constexpr std::array<std::uint8_t, 5> kWhich = {4, 0, 1, 2, 3};
      work(10);
      return change_bit<std::uint8_t>(kWhich[(what - 0xA8) >> 3], byte, what & 7);
    }
    if (what >= 0x80) { // ANDCF, ORCF, XORCF, LDCF and STCF #3,(m)
      work(10);
      return carry_bit<std::uint8_t>(what >> 3 & 7, byte, what & 7);
    }
    switch (what >> 3) {
    case 0x20 >> 3: // LDA RR,m
      work(8);
      return store(short_register<std::uint16_t>(what), static_cast<std::uint16_t>(address & 0xFFFF));
    case 0x30 >> 3: // LDA XRR,m
      work(8);
      return store(short_register<std::uint32_t>(what), address);
    case 0x40 >> 3: // LD (m),R
      work(6);
      return store(byte, load(short_register<std::uint8_t>(what)));
    case 0x50 >> 3: // LD (m),RR
      work(6);
      return store(word, load(short_register<std::uint16_t>(what)));
    case 0x60 >> 3: // LD (m),XRR
      work(8);
      return store(Memory<std::uint32_t>{address}, load(short_register<std::uint32_t>(what)));
    default:
      break;
    }
    switch (what) {
    case 0x00: { // LD (m),#
      const auto value = fetch<std::uint8_t>();
      work(8);
      return store(byte, value);
    }
    case 0x02: { // LDW (m),#
      const auto value = fetch<std::uint16_t>();
      work(10);
      return store(word, value);
    }
    case 0x04: // POP (m)
      work(10);
      return store(byte, pop<std::uint8_t>());
    case 0x06: // POPW (m)
      work(10);
      return store(word, pop<std::uint16_t>());
    case 0x14: { // LD (m),(nn)
      const std::uint32_t from = fetch<std::uint16_t>();
      work(12);
      const auto value = load(Memory<std::uint8_t>{from});
      return store(byte, value);
    }
    case 0x16: { // LDW (m),(nn)
      const std::uint32_t from = fetch<std::uint16_t>();
      work(12);
      const auto value = load(Memory<std::uint16_t>{from});
      return store(word, value);
    }
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
    case 0x2C: // ANDCF, ORCF, XORCF, LDCF and STCF A,(m)
      work(what == 0x2C ? 12 : 10);
      return carry_bit<std::uint8_t>(what & 7, byte, get<std::uint8_t>(kA));
    default:
      return undefined();
    }
  }

  static constexpr std::size_t kAhead = 3; // with as many it looks no further

  Bus& bus_;
  std::array<std::array<std::uint32_t, kPairs>, kBanks> banks_{};
  std::array<std::uint32_t, kPointers> pointers_{};
  std::array<std::uint32_t, kControls> controls_{}; // four sources, four targets, four counts, and the nesting
  std::uint32_t pc_ = 0;
  Flags flags_;
  Flags other_flags_;
  std::uint8_t bank_ = 0;
  std::uint8_t mask_ = 7;
  bool halted_ = false;

  std::uint8_t opcode_ = 0;
  std::int32_t ahead_ = 0;
  std::array<std::uint8_t, 4> queue_{};
  std::uint8_t queued_ = 0;
  std::uint32_t start_ = 0;    // of the instruction
  std::uint8_t repeating_ = 0; // the second byte of a repeated one that isn't finished, or 0
};

} // namespace vitrine::devices
