// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2023, Tom Morton
// Copyright (c) 2021, Iván Izaguirre
// Derived from: https://github.com/tomm/ez80 v0.9.2, src/ (`Cpu`, `Environment`, `DecoderEZ80` and the opcodes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <utility>

namespace vitrine::devices {

// Zilog's eZ80 (README.md): a Z80 with 24-bit registers and addresses, templated on the machine's bus:
//
//   std::uint8_t read(std::uint32_t address);               // each access counts its own clocks, waits included
//   void write(std::uint32_t address, std::uint8_t value);
//   std::uint8_t in(std::uint16_t port);
//   void out(std::uint16_t port, std::uint8_t value);
//   void idle(int clocks);                                  // the processor's own clocks
//   void instruction_start(std::uint32_t pc);
//
// `step()` runs one instruction. The machine keeps the time, asks `accepts_interrupt()` between steps and calls
// `interrupt()` with the vector of its choice, because the eZ80's interrupts come from peripherals on the same chip.
template <class Link>
class Ez80 final {
public:
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kSubtract = 0x02;
  static constexpr std::uint8_t kParity = 0x04;
  static constexpr std::uint8_t kHalf = 0x10;
  static constexpr std::uint8_t kZero = 0x40;
  static constexpr std::uint8_t kSign = 0x80;
  static constexpr std::uint8_t kUndocumented = 0x28;

  enum Pair : int { kBc = 0, kDe = 1, kHl = 2, kIx = 3, kIy = 4, kSp = 5 };

  explicit Ez80(Link& link) : link_(link) {}

  void power_on() {
    pairs_ = {};
    shadow_ = {};
    a_ = f_ = 0xFF;
    shadow_a_ = shadow_f_ = 0;
    reset();
  }
  // The manual's table of what a reset clears; the working registers stay.
  void reset() {
    i_ = r_ = mbase_ = 0;
    pairs_[kIx] = pairs_[kIy] = 0;
    pc_ = spl_ = 0;
    sps_ = 0;
    adl_ = madl_ = iff1_ = iff2_ = false;
    im_ = 0;
    halted_ = nmi_ = shadowed_ = false;
    repeat_ = suffix_ = 0;
  }

  void request_nmi() { nmi_ = true; }
  [[nodiscard]] bool accepts_interrupt() const { return iff1_ && !shadowed_ && !nmi_; }

  // Enters the interrupt whose vector's low byte is `number`: the table is at I, in the page of MBASE for a program
  // in Z80 mode, and its entries are 16 bits wide in either mode.
  void interrupt(std::uint8_t number) {
    leave_halt();
    const std::uint32_t page = adl_ || madl_ ? 0 : static_cast<std::uint32_t>(mbase_) << 16;
    const std::uint32_t entry = page | static_cast<std::uint32_t>(i_) << 8 | number;
    const std::uint32_t vector = link_.read(entry) | static_cast<std::uint32_t>(link_.read(entry + 1)) << 8;
    link_.idle(5); // eleven clocks in all, as measured on an eZ80F92
    iff1_ = iff2_ = false;
    push_return();
    pc_ = vector;
  }

  void step() {
    if (nmi_) {
      nmi_ = false;
      leave_halt();
      iff2_ = iff1_;
      iff1_ = false;
      push_return();
      pc_ = 0x66;
      return;
    }
    if (halted_) {
      link_.idle(1);
      return;
    }
    shadowed_ = false;
    link_.instruction_start(pc());
    if (repeat_ != 0) { // a block instruction's opcode is not fetched again for each turn
      const std::uint8_t op = repeat_;
      repeat_ = 0;
      again_ = true;
      advance(suffix_ != 0 ? 3 : 2);
      set_sizes();
      execute_ed(op);
      again_ = false;
    } else {
      suffix_ = 0;
      std::uint8_t op = fetch();
      while (op == 0x40 || op == 0x49 || op == 0x52 || op == 0x5B) {
        suffix_ = op;
        op = fetch();
      }
      set_sizes();
      execute(op);
    }
    r_ = static_cast<std::uint8_t>((r_ & 0x80) | ((r_ + 1) & 0x7F));
  }

  // ---- what the machine and its debugger look at ----
  [[nodiscard]] std::uint32_t pc() const { return adl_ ? pc_ : page() | (pc_ & 0xFFFF); }
  [[nodiscard]] std::uint32_t pair(int which) const { return which == kSp ? spl_ : pairs_[which]; }
  [[nodiscard]] std::uint16_t sps() const { return sps_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t f() const { return f_; }
  [[nodiscard]] std::uint8_t i() const { return i_; }
  [[nodiscard]] std::uint8_t mbase() const { return mbase_; }
  [[nodiscard]] bool adl() const { return adl_; }
  [[nodiscard]] bool madl() const { return madl_; }
  [[nodiscard]] bool halted() const { return halted_; }
  void set_pc(std::uint32_t value) { pc_ = value & 0xFFFFFF; }
  void set_adl(bool value) { adl_ = value; }
  void set_a(std::uint8_t value) { a_ = value; }
  void set_f(std::uint8_t value) { f_ = value; }
  void set_mbase(std::uint8_t value) { mbase_ = value; }
  void set_pair(int which, std::uint32_t value) { (which == kSp ? spl_ : pairs_[which]) = value & 0xFFFFFF; }
  void set_sps(std::uint16_t value) { sps_ = value; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("ez80", 1, [&] {
      archive.sync_array("pairs", std::span(pairs_));
      archive.sync_array("shadow", std::span(shadow_));
      archive.sync("a", a_);
      archive.sync("f", f_);
      archive.sync("shadow_a", shadow_a_);
      archive.sync("shadow_f", shadow_f_);
      archive.sync("pc", pc_);
      archive.sync("spl", spl_);
      archive.sync("sps", sps_);
      archive.sync("i", i_);
      archive.sync("r", r_);
      archive.sync("mbase", mbase_);
      archive.sync("im", im_);
      archive.sync("adl", adl_);
      archive.sync("madl", madl_);
      archive.sync("iff1", iff1_);
      archive.sync("iff2", iff2_);
      archive.sync("halted", halted_);
      archive.sync("nmi", nmi_);
      archive.sync("shadowed", shadowed_);
      archive.sync("repeat", repeat_);
      archive.sync("suffix", suffix_);
    });
  }

private:
  // The suffixes, by their opcodes: the first letter is the size of the operation, the second the immediate's.
  static constexpr std::uint8_t kSis = 0x40, kLis = 0x49, kSil = 0x52, kLil = 0x5B;

  static constexpr std::array<bool, 256> make_set(std::initializer_list<int> list) {
    std::array<bool, 256> set{};
    for (const int op : list) {
      set[static_cast<std::size_t>(op)] = true;
    }
    return set;
  }
  // The opcodes that exist after DD and FD; the others are illegal, and trap.
  static constexpr std::array<bool, 256> kIndexed =
      make_set({0x07, 0x09, 0x0F, 0x17, 0x19, 0x1F, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x29, 0x2A, 0x2B,
                0x2C, 0x2D, 0x2E, 0x2F, 0x31, 0x34, 0x35, 0x36, 0x37, 0x39, 0x3E, 0x3F, 0x44, 0x45, 0x46, 0x4C,
                0x4D, 0x4E, 0x54, 0x55, 0x56, 0x5C, 0x5D, 0x5E, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67,
                0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x77, 0x7C,
                0x7D, 0x7E, 0x84, 0x85, 0x86, 0x8C, 0x8D, 0x8E, 0x94, 0x95, 0x96, 0x9C, 0x9D, 0x9E, 0xA4, 0xA5,
                0xA6, 0xAC, 0xAD, 0xAE, 0xB4, 0xB5, 0xB6, 0xBC, 0xBD, 0xBE, 0xE1, 0xE3, 0xE5, 0xE9, 0xF9});

  // ---- sizes and addresses ----
  void set_sizes() {
    long_ = suffix_ == 0 ? adl_ : suffix_ == kLis || suffix_ == kLil;
    long_immediate_ = suffix_ == 0 ? adl_ : suffix_ == kSil || suffix_ == kLil;
  }
  [[nodiscard]] std::uint32_t page() const { return static_cast<std::uint32_t>(mbase_) << 16; }
  // `by` more, within 24 bits or within the 64K page.
  [[nodiscard]] static std::uint32_t wrap(std::uint32_t address, std::uint32_t by, bool is_long) {
    return is_long ? (address + by) & 0xFFFFFF : (address & 0xFF0000) | ((address + by) & 0xFFFF);
  }
  void advance(int by) { pc_ = wrap(pc(), static_cast<std::uint32_t>(by), adl_); }
  [[nodiscard]] std::uint8_t fetch() {
    const std::uint32_t at = pc();
    pc_ = wrap(at, 1, adl_);
    return link_.read(at);
  }
  [[nodiscard]] std::uint32_t fetch_immediate() {
    std::uint32_t value = fetch();
    value |= static_cast<std::uint32_t>(fetch()) << 8;
    if (long_immediate_) {
      value |= static_cast<std::uint32_t>(fetch()) << 16;
    }
    return value;
  }
  // An immediate that is an address: a 16-bit operation keeps to the page.
  [[nodiscard]] std::uint32_t fetch_address() {
    const std::uint32_t value = fetch_immediate();
    return long_ ? value : page() | (value & 0xFFFF);
  }

  [[nodiscard]] std::uint32_t get(int which) const {
    if (which == kSp) {
      return long_ ? spl_ : sps_;
    }
    return long_ ? pairs_[which] : pairs_[which] & 0xFFFF;
  }
  void set(int which, std::uint32_t value) {
    if (which == kSp) {
      if (long_) {
        spl_ = value & 0xFFFFFF;
      } else {
        sps_ = static_cast<std::uint16_t>(value);
      }
      return;
    }
    pairs_[which] = value & (long_ ? 0xFFFFFFu : 0xFFFFu);
  }
  [[nodiscard]] std::uint32_t at(int which, int displacement = 0) const {
    const std::uint32_t sum = get(which) + static_cast<std::uint32_t>(displacement);
    return long_ ? sum & 0xFFFFFF : page() | (sum & 0xFFFF);
  }
  [[nodiscard]] std::uint32_t load(std::uint32_t address) {
    std::uint32_t value = link_.read(address);
    value |= static_cast<std::uint32_t>(link_.read(wrap(address, 1, long_))) << 8;
    if (long_) {
      value |= static_cast<std::uint32_t>(link_.read(wrap(address, 2, true))) << 16;
    }
    return value;
  }
  void store(std::uint32_t address, std::uint32_t value) {
    link_.write(address, static_cast<std::uint8_t>(value));
    link_.write(wrap(address, 1, long_), static_cast<std::uint8_t>(value >> 8));
    if (long_) {
      link_.write(wrap(address, 2, true), static_cast<std::uint8_t>(value >> 16));
    }
  }

  // ---- the 8-bit registers, numbered as in the opcodes: B C D E H L (HL) A ----
  // `index` is the pair that stands for HL: IX or IY after DD or FD.
  [[nodiscard]] std::uint8_t reg(int which, int index = kHl) const {
    if (which == 7) {
      return a_;
    }
    const std::uint32_t value = pairs_[which >> 1 == 2 ? index : which >> 1];
    return static_cast<std::uint8_t>((which & 1) != 0 ? value : value >> 8);
  }
  void set_reg(int which, std::uint8_t value, int index = kHl) {
    if (which == 7) {
      a_ = value;
      return;
    }
    std::uint32_t& whole = pairs_[which >> 1 == 2 ? index : which >> 1];
    whole = (which & 1) != 0 ? (whole & 0xFFFF00) | value : (whole & 0xFF00FF) | static_cast<std::uint32_t>(value) << 8;
  }

  // ---- the stacks ----
  void push_short(std::uint8_t value) {
    --sps_;
    link_.write(page() | sps_, value);
  }
  [[nodiscard]] std::uint8_t pop_short() { return link_.read(page() | sps_++); }
  void push_long(std::uint8_t value) {
    spl_ = (spl_ - 1) & 0xFFFFFF;
    link_.write(spl_, value);
  }
  [[nodiscard]] std::uint8_t pop_long() {
    const std::uint32_t from = spl_;
    spl_ = (spl_ + 1) & 0xFFFFFF;
    return link_.read(from);
  }
  void push(std::uint32_t value) {
    if (long_) {
      push_long(static_cast<std::uint8_t>(value >> 16));
      push_long(static_cast<std::uint8_t>(value >> 8));
      push_long(static_cast<std::uint8_t>(value));
    } else {
      push_short(static_cast<std::uint8_t>(value >> 8));
      push_short(static_cast<std::uint8_t>(value));
    }
  }
  [[nodiscard]] std::uint32_t pop() {
    std::uint32_t value = long_ ? pop_long() : pop_short();
    value |= static_cast<std::uint32_t>(long_ ? pop_long() : pop_short()) << 8;
    if (long_) {
      value |= static_cast<std::uint32_t>(pop_long()) << 16;
    }
    return value;
  }
  void leave_halt() {
    halted_ = false;
    repeat_ = suffix_ = 0;
  }
  // The return address of an interrupt. With mixed memory modes the long stack also gets the mode, and the handler
  // runs in ADL mode.
  void push_return() {
    const std::uint32_t from = pc();
    if (!adl_ && !madl_) {
      push_short(static_cast<std::uint8_t>(from >> 8));
      push_short(static_cast<std::uint8_t>(from));
      return;
    }
    if (adl_) {
      push_long(static_cast<std::uint8_t>(from >> 16));
    }
    push_long(static_cast<std::uint8_t>(from >> 8));
    push_long(static_cast<std::uint8_t>(from));
    if (madl_) {
      push_long(adl_ ? 3 : 2);
    }
    adl_ = true;
  }
  // An illegal instruction: like RST 0 in the mode the program is in, with PC after the last byte that was good.
  void trap(int back) {
    advance(-back);
    const std::uint32_t from = pc();
    long_ = adl_;
    push(from);
    if (madl_) {
      push_long(adl_ ? 3 : 2);
    }
    pc_ = 0;
  }

  // ---- flags and arithmetic ----
  [[nodiscard]] bool flag(std::uint8_t mask) const { return (f_ & mask) != 0; }
  void put_flag(std::uint8_t mask, bool on) { f_ = static_cast<std::uint8_t>(on ? f_ | mask : f_ & ~mask); }
  [[nodiscard]] static std::uint8_t sign_zero(std::uint8_t value) {
    return static_cast<std::uint8_t>((value & (kSign | kUndocumented)) | (value == 0 ? kZero : 0));
  }
  [[nodiscard]] static std::uint8_t parity(std::uint8_t value) { return (std::popcount(value) & 1) == 0 ? kParity : 0; }
  // S, Z and P of a byte with H and N off; the carry stays.
  void byte_flags(std::uint8_t value) {
    f_ = static_cast<std::uint8_t>((f_ & kCarry) | sign_zero(value) | parity(value));
  }
  std::uint8_t add(std::uint8_t left, std::uint8_t right, bool carry) {
    const int sum = left + right + (carry ? 1 : 0);
    const int changed = left ^ right ^ sum;
    f_ = static_cast<std::uint8_t>(sign_zero(static_cast<std::uint8_t>(sum)) | (sum > 0xFF ? kCarry : 0) |
                                   (changed & kHalf) | (((changed >> 8 ^ changed >> 7) & 1) != 0 ? kParity : 0));
    return static_cast<std::uint8_t>(sum);
  }
  std::uint8_t subtract(std::uint8_t left, std::uint8_t right, bool borrow) {
    const int difference = left - right - (borrow ? 1 : 0);
    const int changed = left ^ right ^ difference;
    f_ = static_cast<std::uint8_t>(sign_zero(static_cast<std::uint8_t>(difference)) | (difference < 0 ? kCarry : 0) |
                                   (changed & kHalf) | (((changed >> 8 ^ changed >> 7) & 1) != 0 ? kParity : 0) |
                                   kSubtract);
    return static_cast<std::uint8_t>(difference);
  }
  void logic(std::uint8_t value, bool is_and) {
    f_ = static_cast<std::uint8_t>(sign_zero(value) | parity(value) | (is_and ? kHalf : 0));
  }
  void compare(std::uint8_t right) {
    subtract(a_, right, false);
    f_ = static_cast<std::uint8_t>((f_ & ~kUndocumented) | (right & kUndocumented));
  }
  void alu(int operation, std::uint8_t value) {
    switch (operation & 7) {
    case 0:
      a_ = add(a_, value, false);
      break;
    case 1:
      a_ = add(a_, value, flag(kCarry));
      break;
    case 2:
      a_ = subtract(a_, value, false);
      break;
    case 3:
      a_ = subtract(a_, value, flag(kCarry));
      break;
    case 4:
      logic(a_ &= value, true);
      break;
    case 5:
      logic(a_ ^= value, false);
      break;
    case 6:
      logic(a_ |= value, false);
      break;
    default:
      compare(value);
      break;
    }
  }
  std::uint8_t step_byte(std::uint8_t value, bool up) {
    const bool carry = flag(kCarry);
    const std::uint8_t result = up ? add(value, 1, false) : subtract(value, 1, false);
    put_flag(kCarry, carry);
    return result;
  }
  // ADD HL,rr. The half carry is out of bit 11 in 24-bit sums too.
  void add_pair(int to, int from) {
    const std::uint32_t left = get(to), right = get(from), sum = left + right;
    const int top = long_ ? 16 : 8;
    f_ = static_cast<std::uint8_t>((f_ & (kSign | kZero | kParity)) | (sum >> top & kUndocumented) |
                                   ((left ^ right ^ sum) >> 8 & kHalf) | (sum >> (top + 8) & kCarry));
    set(to, sum);
  }
  void add_pair_carry(int from, bool is_subtract) {
    const std::uint32_t left = get(kHl), right = get(from), carry = f_ & kCarry;
    const std::uint32_t result = is_subtract ? left - right - carry : left + right + carry;
    const int top = long_ ? 16 : 8;
    const std::uint32_t changed = left ^ right ^ result;
    const std::uint32_t mask = long_ ? 0xFFFFFF : 0xFFFF;
    f_ = static_cast<std::uint8_t>((result >> top & (kSign | kUndocumented)) | ((result & mask) == 0 ? kZero : 0) |
                                   (changed >> 8 & kHalf) | (changed >> (top + 8) & kCarry) |
                                   (((changed >> (top + 8) ^ changed >> (top + 7)) & 1) != 0 ? kParity : 0) |
                                   (is_subtract ? kSubtract : 0));
    set(kHl, result);
  }
  void decimal_adjust() {
    const int low = a_ & 0x0F;
    const bool subtracting = flag(kSubtract), half = flag(kHalf);
    const bool low_six = half || low > 9, high_six = flag(kCarry) || a_ > 0x99;
    const int by = (low_six ? 0x06 : 0) + (high_six ? 0x60 : 0);
    a_ = static_cast<std::uint8_t>(subtracting ? a_ - by : a_ + by);
    const bool new_half = subtracting ? half && low < 6 : low > 9;
    f_ = static_cast<std::uint8_t>(sign_zero(a_) | parity(a_) | (f_ & kSubtract) | (new_half ? kHalf : 0) |
                                   (high_six ? kCarry : 0));
  }
  std::uint8_t rotate(int operation, std::uint8_t value) {
    const bool carry = flag(kCarry), top = (value & 0x80) != 0, bottom = (value & 1) != 0;
    bool in = false;
    switch (operation & 7) {
    case 0: // RLC
      in = top;
      break;
    case 1: // RRC
      in = bottom;
      break;
    case 2: // RL
    case 3: // RR
      in = carry;
      break;
    case 5: // SRA
      in = top;
      break;
    default: // SLA, SRL
      break;
    }
    const bool right = (operation & 1) != 0;
    const std::uint8_t result =
        static_cast<std::uint8_t>(right ? value >> 1 | (in ? 0x80 : 0) : value << 1 | (in ? 1 : 0));
    f_ = static_cast<std::uint8_t>(sign_zero(result) | parity(result) | ((right ? bottom : top) ? kCarry : 0));
    return result;
  }
  void test_bit(int bit, std::uint8_t value, std::uint8_t undocumented) {
    const int found = value & 1 << bit;
    f_ = static_cast<std::uint8_t>((f_ & kCarry) | (found & kSign) | (found == 0 ? kZero | kParity : 0) | kHalf |
                                   (undocumented & kUndocumented));
  }
  [[nodiscard]] bool condition(int which) const {
    static constexpr std::array<std::uint8_t, 4> kMasks = {kZero, kCarry, kParity, kSign};
    return flag(kMasks[which >> 1 & 3]) == ((which & 1) != 0);
  }

  // ---- jumps ----
  void relative(bool taken, int clocks) {
    const auto distance = static_cast<std::int8_t>(fetch());
    if (taken) {
      link_.idle(clocks);
      advance(distance);
    }
  }
  void jump(bool taken) {
    const std::uint32_t target = fetch_address();
    if (taken) {
      if (suffix_ == kSis) {
        adl_ = false;
      } else if (suffix_ == kLil) {
        adl_ = true;
      }
      link_.idle(1);
      pc_ = target;
    }
  }
  // A call from one mode into the other keeps the return address on the short stack for a short program, and the mode
  // to go back to on the long one. Suffixes that the manual leaves out do what they were seen to do.
  void call(std::uint32_t target) {
    const std::uint32_t from = pc();
    const auto middle = static_cast<std::uint8_t>(from >> 8), low = static_cast<std::uint8_t>(from);
    if (adl_) {
      if (suffix_ == kSis || suffix_ == kLis) {
        push_short(middle);
        push_short(low);
        push_long(static_cast<std::uint8_t>(from >> 16));
        push_long(3);
        adl_ = false;
      } else {
        long_ = true;
        push(from);
        if (suffix_ == kLil) {
          push_long(3);
        }
      }
    } else if (suffix_ == kLil || suffix_ == kSil) {
      push_long(middle);
      push_long(low);
      push_long(2);
      adl_ = true;
    } else if (suffix_ == kLis) {
      push_long(middle);
      push_long(low);
    } else {
      push_short(middle);
      push_short(low);
      if (suffix_ == kSis) {
        push_long(2);
      }
    }
    pc_ = target & 0xFFFFFF;
  }
  void restart(std::uint8_t target) {
    const std::uint32_t from = pc();
    const auto middle = static_cast<std::uint8_t>(from >> 8), low = static_cast<std::uint8_t>(from);
    if (adl_) {
      if (suffix_ == kSil || suffix_ == kSis) {
        push_short(middle);
        push_short(low);
        push_long(static_cast<std::uint8_t>(from >> 16));
        push_long(3);
        adl_ = false;
      } else {
        long_ = true;
        push(from);
        if (suffix_ != 0) {
          push_long(3);
        }
      }
    } else if (suffix_ == kLis || suffix_ == kLil) {
      push_long(middle);
      push_long(low);
      push_long(2);
      adl_ = true;
    } else {
      push_short(middle);
      push_short(low);
      if (suffix_ != 0) {
        push_long(2);
      }
    }
    pc_ = target;
  }
  void give_back() {
    link_.idle(2);
    if (suffix_ != kLis && suffix_ != kLil) {
      pc_ = pop();
      return;
    }
    const bool to_adl = (pop_long() & 1) != 0;
    std::uint32_t target = 0;
    if (adl_) {
      target = pop_long();
      target |= static_cast<std::uint32_t>(pop_long()) << 8;
      if (to_adl) {
        target |= static_cast<std::uint32_t>(pop_long()) << 16;
      }
    } else {
      if (to_adl) {
        target = static_cast<std::uint32_t>(pop_long()) << 16;
      }
      target |= pop_short();
      target |= static_cast<std::uint32_t>(pop_short()) << 8;
    }
    adl_ = to_adl;
    pc_ = target;
  }

  // ---- the block instructions ----
  void turn_again(std::uint8_t op) {
    repeat_ = op;
    advance(suffix_ != 0 ? -3 : -2);
  }
  std::uint32_t count_down() {
    set(kBc, get(kBc) - 1);
    return get(kBc);
  }
  void move_pair(int which, bool up) { set(which, up ? get(which) + 1 : get(which) - 1); }
  void block_flags(std::uint8_t value) {
    f_ = static_cast<std::uint8_t>((f_ & ~kUndocumented) | (value & 0x08) | (value << 4 & 0x20));
  }
  void block_load(std::uint8_t op) {
    const bool up = (op & 8) == 0;
    const std::uint8_t value = link_.read(at(kHl));
    link_.write(at(kDe), value);
    link_.idle(1);
    move_pair(kDe, up);
    move_pair(kHl, up);
    const bool more = count_down() != 0;
    block_flags(static_cast<std::uint8_t>(value + a_));
    put_flag(kSubtract | kHalf, false);
    put_flag(kParity, more);
    if ((op & 0x10) != 0 && more) {
      turn_again(op);
    }
  }
  void block_compare(std::uint8_t op) {
    const std::uint8_t value = link_.read(at(kHl));
    if ((op & 0x10) != 0) {
      link_.idle(again_ ? 2 : 1);
    }
    const bool carry = flag(kCarry);
    subtract(a_, value, false);
    block_flags(static_cast<std::uint8_t>(a_ - value - (flag(kHalf) ? 1 : 0)));
    move_pair(kHl, (op & 8) == 0);
    const bool more = count_down() != 0;
    put_flag(kParity, more);
    put_flag(kCarry, carry);
    if ((op & 0x10) != 0 && more && a_ != value) {
      turn_again(op);
    }
  }
  // The four families of block input and output differ in the port and in what counts.
  enum class Family { kZ80, kPage, kTwo, kTwoRepeat, kFixed };
  void block_io(std::uint8_t op, Family family, bool input, bool up, bool repeat) {
    const bool by_de = family == Family::kTwoRepeat || family == Family::kFixed;
    const auto port = static_cast<std::uint16_t>(family == Family::kPage ? pairs_[kBc] & 0xFF
                                                 : by_de                 ? pairs_[kDe]
                                                                         : pairs_[kBc]);
    std::uint8_t value = 0;
    if (input) {
      value = link_.in(port);
      link_.write(at(kHl), value);
    } else {
      value = link_.read(at(kHl));
      link_.out(port, value);
    }
    link_.idle(1);
    move_pair(kHl, up);
    bool more = false;
    if (by_de) {
      if (family == Family::kTwoRepeat) {
        move_pair(kDe, up);
      }
      more = count_down() != 0;
    } else {
      const std::uint8_t before = reg(0);
      const auto left = static_cast<std::uint8_t>(before - 1);
      set_reg(0, left);
      more = left != 0;
      if (family != Family::kZ80) {
        set_reg(1, static_cast<std::uint8_t>(up ? reg(1) + 1 : reg(1) - 1));
      }
      if (family == Family::kPage && !(input && repeat)) {
        f_ = static_cast<std::uint8_t>((f_ & kUndocumented) | (left & kSign) | ((before & 0x0F) == 0 ? kHalf : 0));
      }
    }
    put_flag(kZero, !more);
    put_flag(kSubtract, (value & 0x80) != 0);
    if (repeat && more) {
      turn_again(op);
    }
  }

  // ---- the instructions ----
  // The byte (HL), or (IX+d) with the displacement that follows the opcode.
  [[nodiscard]] std::uint32_t operand(int index) {
    return index == kHl ? at(kHl) : at(index, static_cast<std::int8_t>(fetch()));
  }

  void execute(std::uint8_t op) {
    switch (op) {
    case 0xCB: {
      const std::uint8_t next = fetch();
      if ((next & 0xF8) == 0x30) {
        trap(1);
        return;
      }
      execute_cb(next);
      return;
    }
    case 0xDD:
    case 0xFD: {
      const int index = op == 0xDD ? kIx : kIy;
      const std::uint8_t next = fetch();
      if (next == 0xCB) {
        const auto displacement = static_cast<std::int8_t>(fetch());
        const std::uint8_t last = fetch();
        if ((last & 7) != 6 || last == 0x36) {
          trap(2);
          return;
        }
        execute_memory_bit(last, at(index, displacement));
        return;
      }
      if (!kIndexed[next]) {
        trap(1);
        return;
      }
      if (!execute_index_load(next, index)) {
        execute_main(next, index);
      }
      return;
    }
    case 0xED:
      execute_ed(fetch());
      return;
    default:
      execute_main(op, kHl);
      return;
    }
  }

  // The eZ80's loads of whole pairs from and to (IX+d), after DD and FD only.
  bool execute_index_load(std::uint8_t op, int index) {
    const int other = index == kIx ? kIy : kIx;
    int to = -1, from = -1;
    switch (op) {
    case 0x07:
    case 0x17:
    case 0x27:
      to = op >> 4;
      break;
    case 0x31:
      to = other;
      break;
    case 0x37:
      to = index;
      break;
    case 0x0F:
    case 0x1F:
    case 0x2F:
      from = op >> 4;
      break;
    case 0x3E:
      from = other;
      break;
    case 0x3F:
      from = index;
      break;
    default:
      return false;
    }
    const std::uint32_t address = operand(index);
    if (to >= 0) {
      set(to, load(address));
    } else {
      store(address, get(from));
    }
    return true;
  }

  void execute_main(std::uint8_t op, int index) {
    const int x = op >> 6, y = op >> 3 & 7, z = op & 7, p = op >> 4 & 3;
    const int named = p == 2 ? index : p == 3 ? static_cast<int>(kSp) : p; // BC, DE, HL (or IX, IY) or SP
    if (x == 1) {
      if (op == 0x76) {
        halted_ = true;
      } else if (z == 6) { // H and L stay themselves next to (IX+d)
        set_reg(y, link_.read(operand(index)));
      } else if (y == 6) {
        const std::uint32_t address = operand(index);
        link_.write(address, reg(z));
      } else {
        set_reg(y, reg(z, index), index);
      }
      return;
    }
    if (x == 2) {
      alu(y, z == 6 ? link_.read(operand(index)) : reg(z, index));
      return;
    }
    if (x == 0) {
      switch (z) {
      case 0:
        if (y == 0) {
          return; // NOP
        }
        if (y == 1) {
          std::swap(a_, shadow_a_);
          std::swap(f_, shadow_f_);
        } else if (y == 2) { // DJNZ
          const auto left = static_cast<std::uint8_t>(reg(0) - 1);
          set_reg(0, left);
          relative(left != 0, 2);
        } else {
          relative(y == 3 || condition(y - 4), y == 3 ? 1 : 2);
        }
        return;
      case 1:
        if ((op & 8) != 0) {
          add_pair(index, named);
        } else {
          set(named, fetch_immediate());
        }
        return;
      case 2:
        switch (y) {
        case 0:
        case 2:
          link_.write(at(p), a_);
          return;
        case 1:
        case 3:
          a_ = link_.read(at(p));
          return;
        case 4:
          store(fetch_address(), get(index));
          return;
        case 5:
          set(index, load(fetch_address()));
          return;
        case 6:
          link_.write(fetch_address(), a_);
          return;
        default:
          a_ = link_.read(fetch_address());
          return;
        }
      case 3:
        move_pair(named, (op & 8) == 0);
        return;
      case 4:
      case 5:
        if (y == 6) {
          const std::uint32_t address = operand(index);
          const std::uint8_t value = step_byte(link_.read(address), z == 4);
          link_.idle(1);
          link_.write(address, value);
        } else {
          set_reg(y, step_byte(reg(y, index), z == 4), index);
        }
        return;
      case 6:
        if (y == 6) {
          const std::uint32_t address = operand(index);
          link_.write(address, fetch());
        } else {
          set_reg(y, fetch(), index);
        }
        return;
      default:
        accumulator(y);
        return;
      }
    }
    switch (z) {
    case 0:
      if (condition(y)) {
        give_back();
      } else {
        link_.idle(1);
      }
      return;
    case 1:
      switch (y) {
      case 1:
        give_back();
        return;
      case 3:
        for (int which = kBc; which <= kHl; ++which) {
          std::swap(pairs_[which], shadow_[which]);
        }
        return;
      case 5: // JP (HL): a suffix changes the mode
        pc_ = at(index);
        link_.idle(1);
        adl_ = long_;
        return;
      case 7:
        set(kSp, get(index));
        return;
      case 6: { // POP AF
        const std::uint32_t value = pop();
        a_ = static_cast<std::uint8_t>(value >> 8);
        f_ = static_cast<std::uint8_t>(value);
        return;
      }
      default:
        set(named, pop());
        return;
      }
    case 2:
      jump(condition(y));
      return;
    case 3:
      switch (y) {
      case 0:
        jump(true);
        return;
      case 2:
        link_.out(static_cast<std::uint16_t>(a_ << 8 | fetch()), a_);
        return;
      case 3:
        a_ = link_.in(static_cast<std::uint16_t>(a_ << 8 | fetch()));
        return;
      case 4: { // EX (SP),HL: a short one leaves the register's top byte
        const std::uint32_t address = at(kSp);
        const std::uint32_t before = get(index), value = load(address);
        pairs_[index] = long_ ? value : (pairs_[index] & 0xFF0000) | value;
        store(address, before);
        return;
      }
      case 5: {
        const std::uint32_t before = get(kHl);
        set(kHl, get(kDe));
        set(kDe, before);
        return;
      }
      case 6:
        iff1_ = iff2_ = false;
        return;
      default:
        iff1_ = iff2_ = true;
        shadowed_ = true; // no interrupt until the next instruction is done
        return;
      }
    case 4: {
      const std::uint32_t target = fetch_immediate();
      if (condition(y)) {
        call(target);
      }
      return;
    }
    case 5:
      if (y == 1) {
        call(fetch_immediate());
      } else if (y == 6) {
        push(static_cast<std::uint32_t>(a_ << 8 | f_));
      } else {
        push(get(named));
      }
      return;
    case 6:
      alu(y, fetch());
      return;
    default:
      restart(static_cast<std::uint8_t>(y * 8));
      return;
    }
  }

  // RLCA to CCF.
  void accumulator(int which) {
    switch (which) {
    case 4:
      decimal_adjust();
      return;
    case 5:
      a_ = static_cast<std::uint8_t>(~a_);
      f_ = static_cast<std::uint8_t>((f_ & (kSign | kZero | kParity | kCarry)) | kHalf | kSubtract |
                                     (a_ & kUndocumented));
      return;
    case 6:
      f_ = static_cast<std::uint8_t>((f_ & (kSign | kZero | kParity)) | kCarry | (a_ & kUndocumented));
      return;
    case 7:
      f_ = static_cast<std::uint8_t>((f_ & (kSign | kZero | kParity)) | (flag(kCarry) ? kHalf : kCarry) |
                                     (a_ & kUndocumented));
      return;
    default: {
      const std::uint8_t kept = f_ & (kSign | kZero | kParity);
      a_ = rotate(which, a_);
      f_ = static_cast<std::uint8_t>(kept | (f_ & (kCarry | kUndocumented)));
      return;
    }
    }
  }

  void execute_cb(std::uint8_t op) {
    const int y = op >> 3 & 7, z = op & 7;
    if (z == 6) {
      execute_memory_bit(op, at(kHl));
      return;
    }
    const std::uint8_t value = reg(z);
    switch (op >> 6) {
    case 0:
      set_reg(z, rotate(y, value));
      return;
    case 1:
      test_bit(y, value, value);
      return;
    case 2:
      set_reg(z, static_cast<std::uint8_t>(value & ~(1 << y)));
      return;
    default:
      set_reg(z, static_cast<std::uint8_t>(value | 1 << y));
      return;
    }
  }
  void execute_memory_bit(std::uint8_t op, std::uint32_t address) {
    const int y = op >> 3 & 7;
    const std::uint8_t value = link_.read(address);
    link_.idle(1);
    switch (op >> 6) {
    case 0:
      link_.write(address, rotate(y, value));
      return;
    case 1:
      test_bit(y, value, static_cast<std::uint8_t>(address >> 8));
      return;
    case 2:
      link_.write(address, static_cast<std::uint8_t>(value & ~(1 << y)));
      return;
    default:
      link_.write(address, static_cast<std::uint8_t>(value | 1 << y));
      return;
    }
  }

  void load_address(int to, int from) {
    set(to, get(from) + static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch())));
  }

  void execute_ed(std::uint8_t op) {
    const int y = op >> 3 & 7, z = op & 7, p = op >> 4 & 3;
    const int named = p == 3 ? static_cast<int>(kSp) : p;
    if (op < 0x40) {
      switch (z) {
      case 0: // IN0
        if (y != 6) {
          const std::uint8_t value = link_.in(fetch());
          set_reg(y, value);
          byte_flags(value);
          return;
        }
        break;
      case 1: // OUT0
        if (y == 6) {
          set(kIy, load(at(kHl)));
        } else {
          link_.out(fetch(), reg(y));
        }
        return;
      case 2:
      case 3: // LEA; 32 and 33 are the index registers' own
        if ((op & 8) == 0) {
          const int from = z == 2 ? kIx : kIy;
          load_address(p == 3 ? from : p, from);
          return;
        }
        break;
      case 4:
        logic(a_ & (y == 6 ? link_.read(at(kHl)) : reg(y)), true);
        return;
      case 6:
        if (op == 0x3E) {
          store(at(kHl), get(kIy));
          return;
        }
        break;
      case 7: {
        const int which = p == 3 ? static_cast<int>(kIx) : p;
        if ((op & 8) != 0) {
          store(at(kHl), get(which));
        } else {
          set(which, load(at(kHl)));
        }
        return;
      }
      default:
        break;
      }
      trap(1);
      return;
    }
    if (op < 0x80) {
      switch (z) {
      case 0:
        if (y != 6) {
          const std::uint8_t value = link_.in(static_cast<std::uint16_t>(pairs_[kBc]));
          set_reg(y, value);
          byte_flags(value);
          return;
        }
        break;
      case 1:
        if (y != 6) {
          link_.out(static_cast<std::uint16_t>(pairs_[kBc]), reg(y));
          return;
        }
        break;
      case 2:
        add_pair_carry(named, (op & 8) == 0);
        return;
      case 3: {
        const std::uint32_t address = fetch_address();
        if ((op & 8) != 0) {
          set(named, load(address));
        } else {
          store(address, get(named));
        }
        return;
      }
      case 4:
        if ((op & 8) != 0) { // MLT
          const std::uint32_t both = get(named);
          set(named, (both & 0xFF) * (both >> 8 & 0xFF));
          link_.idle(4);
          return;
        }
        if (op == 0x44) {
          a_ = subtract(0, a_, false);
        } else if (op == 0x54) {
          load_address(kIx, kIy);
        } else if (op == 0x64) {
          logic(a_ & fetch(), true);
        } else { // TSTIO
          const std::uint8_t mask = fetch();
          logic(link_.in(static_cast<std::uint16_t>(pairs_[kBc] & 0xFF)) & mask, true);
        }
        return;
      default:
        break;
      }
      if (execute_ed_single(op)) {
        return;
      }
      trap(1);
      return;
    }
    const bool up = (op & 8) == 0, repeat = (op & 0x10) != 0, input = (op & 1) == 0;
    if (op >= 0xA0 && op < 0xC0) {
      switch (z) {
      case 0:
        block_load(op);
        return;
      case 1:
        block_compare(op);
        return;
      case 2:
      case 3:
        block_io(op, Family::kZ80, input, up, repeat);
        return;
      case 4:
        block_io(op, repeat ? Family::kTwoRepeat : Family::kTwo, false, up, repeat);
        return;
      default:
        break;
      }
    } else if (op < 0xA0) {
      if (z == 2 || z == 3) {
        block_io(op, Family::kPage, input, up, repeat);
        return;
      }
      if (z == 4) {
        block_io(op, repeat ? Family::kTwoRepeat : Family::kTwo, true, up, repeat);
        return;
      }
    } else if ((op & 0xF6) == 0xC2) { // INIRX, INDRX, OTIRX, OTDRX
      block_io(op, Family::kFixed, input, up, true);
      return;
    }
    trap(1);
  }
  bool execute_ed_single(std::uint8_t op) {
    switch (op) {
    case 0x45: // RETN
      give_back();
      iff1_ = iff2_;
      return true;
    case 0x4D: // RETI
      give_back();
      return true;
    case 0x55:
      load_address(kIy, kIx);
      return true;
    case 0x65: // PEA
    case 0x66: {
      const std::uint32_t base = get(op == 0x65 ? kIx : kIy);
      push(base + static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch())));
      return true;
    }
    case 0x6D: // LD MB,A: nothing in Z80 mode
      if (adl_) {
        mbase_ = a_;
      }
      return true;
    case 0x6E:
      a_ = mbase_;
      return true;
    case 0x7D:
      madl_ = true;
      return true;
    case 0x7E:
      madl_ = false;
      return true;
    case 0x46:
      im_ = 0;
      return true;
    case 0x56:
      im_ = 1;
      return true;
    case 0x5E:
      im_ = 2;
      return true;
    case 0x76: // SLP
      halted_ = true;
      return true;
    case 0x47:
      i_ = a_;
      return true;
    case 0x4F:
      r_ = a_;
      return true;
    case 0x57:
    case 0x5F:
      a_ = op == 0x57 ? i_ : r_;
      f_ = static_cast<std::uint8_t>((f_ & (kCarry | kUndocumented)) | (a_ & kSign) | (a_ == 0 ? kZero : 0) |
                                     (iff2_ ? kParity : 0));
      return true;
    case 0x67:   // RRD
    case 0x6F: { // RLD
      const std::uint32_t address = at(kHl);
      const std::uint8_t value = link_.read(address);
      const int low = a_ & 0x0F;
      const bool right = op == 0x67;
      link_.write(address, static_cast<std::uint8_t>(right ? low << 4 | value >> 4 : value << 4 | low));
      a_ = static_cast<std::uint8_t>((a_ & 0xF0) | (right ? value & 0x0F : value >> 4));
      byte_flags(a_);
      return true;
    }
    default:
      return false;
    }
  }

  Link& link_;
  std::array<std::uint32_t, 5> pairs_{};  // BC DE HL IX IY, 24 bits each
  std::array<std::uint32_t, 3> shadow_{}; // BC' DE' HL'
  std::uint8_t a_ = 0xFF, f_ = 0xFF, shadow_a_ = 0, shadow_f_ = 0;
  std::uint32_t pc_ = 0, spl_ = 0;
  std::uint16_t sps_ = 0;
  std::uint8_t i_ = 0, r_ = 0, mbase_ = 0, im_ = 0;
  bool adl_ = false, madl_ = false, iff1_ = false, iff2_ = false;
  bool halted_ = false, nmi_ = false, shadowed_ = false;
  std::uint8_t repeat_ = 0; // the block instruction that has another turn to go, or 0
  std::uint8_t suffix_ = 0;
  // Within an instruction only.
  bool long_ = false, long_immediate_ = false, again_ = false;
};

} // namespace vitrine::devices
