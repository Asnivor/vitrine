// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Tomasz Slanina, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/cpu/v810/v810.cpp (what the instructions do and how long they take)
// Modifications: Copyright (C) 2026 Vitrine contributors

// NEC's V810 (uPD70732), and the NVC of the Virtual Boy, which is one with a few more instructions. See README.md.

#pragma once

#include "devices/cpu/v810/v810_float.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

enum class V810Kind : std::uint8_t {
  V810,
  Nvc, // the Virtual Boy's
};

enum class V810Access : std::uint8_t { Fetch, Read, Write, ReadPort, WritePort };

// Link is called directly and has:
//   std::uint32_t v810_read(std::uint32_t address, int bytes);              // 1, 2 or 4, aligned; low bits
//   void v810_write(std::uint32_t address, std::uint32_t value, int bytes);
//       // the whole register: a board that takes more of it than it was offered sees that
//   std::uint32_t v810_read_port(std::uint32_t address, int bytes);
//   void v810_write_port(std::uint32_t address, std::uint32_t value, int bytes);
//   std::uint32_t v810_fetch(std::uint32_t address);                        // a halfword of the program
//   int v810_wait(std::uint32_t address, int bytes, V810Access access);     // the clocks that the bus adds
// While an instruction runs, elapsed() says how far into it its access comes.
template <class Link, V810Kind kKind = V810Kind::V810>
class V810 {
public:
  // The program status word.
  static constexpr std::uint32_t kZero = 1U << 0;
  static constexpr std::uint32_t kNegative = 1U << 1;
  static constexpr std::uint32_t kOverflow = 1U << 2;
  static constexpr std::uint32_t kCarry = 1U << 3;
  static constexpr std::uint32_t kFloatInexact = 1U << 4;
  static constexpr std::uint32_t kFloatUnderflow = 1U << 5;
  static constexpr std::uint32_t kFloatOverflow = 1U << 6;
  static constexpr std::uint32_t kFloatByZero = 1U << 7;
  static constexpr std::uint32_t kFloatInvalid = 1U << 8;
  static constexpr std::uint32_t kFloatReserved = 1U << 9;
  static constexpr std::uint32_t kMasksInterrupts = 1U << 12;
  static constexpr std::uint32_t kTrapsAddress = 1U << 13;
  static constexpr std::uint32_t kInException = 1U << 14;
  static constexpr std::uint32_t kInDuplexed = 1U << 15;
  enum SystemRegister : unsigned {
    kEipc = 0,
    kEipsw = 1,
    kFepc = 2,
    kFepsw = 3,
    kEcr = 4,
    kPsw = 5,
    kPir = 6,
    kTkcw = 7,
    kChcw = 24,
    kAdtre = 25,
  };
  static constexpr int kNoInterrupt = -1;

  explicit V810(Link& link) : link_(link) {}

  void power_on() {
    registers_.fill(0);
    eipc_ = eipsw_ = fepc_ = fepsw_ = 0;
    trap_address_ = 0;
    spare29_ = spare31_ = 0;
    reset();
  }
  // The registers keep what they have.
  void reset() {
    pc_ = kResetVector;
    psw_ = kInDuplexed;
    ecr_ = kResetCode;
    cache_on_ = false;
    clear_cache(0, kLines);
    halted_ = dead_ = interrupted_ = false;
    string_words_ = 0;
    last_ = Last::Other;
  }

  // The highest level that asks, 0 to 15, or kNoInterrupt. It has to stay until the program has served it.
  void set_interrupt(int level) { level_ = level; }
  void set_nmi(bool active) {
    nmi_waiting_ = nmi_waiting_ || (active && !nmi_line_);
    nmi_line_ = active;
  }

  // One instruction, or one word of a string of bits, or the way into an interrupt; returns the clocks.
  int step() {
    clocks_ = 0;
    interrupted_ = false;
    if (nmi_waiting_ && (psw_ & kInDuplexed) == 0) {
      nmi_waiting_ = false;
      enter_duplexed(kNmiCode);
      enter_interrupt();
      return clocks_;
    }
    if (takes_interrupt()) {
      take_interrupt();
      return clocks_;
    }
    if (halted_ || dead_) {
      return kIdleClocks;
    }
    if (string_words_ != 0) { // goes on where it was
      run_string(string_code_);
      return clocks_;
    }
    if ((psw_ & kTrapsAddress) != 0 && pc_ == trap_address_) {
      raise(kAddressTrap, kAddressTrap);
      clocks_ += kInterruptClocks;
      return clocks_;
    }
    start_ = pc_;
    now_ = Last::Other;
    const std::uint32_t code = fetch(0);
    execute(code);
    last_ = now_;
    return clocks_;
  }

  // ---- the host's side ----
  [[nodiscard]] int elapsed() const { return clocks_; }
  [[nodiscard]] std::uint32_t pc() const { return pc_; }
  void set_pc(std::uint32_t value) {
    pc_ = value & ~1U;
    string_words_ = 0;
  }
  [[nodiscard]] std::uint32_t psw() const { return psw_; }
  void set_psw(std::uint32_t value) { psw_ = value & kPswBits; }
  [[nodiscard]] std::uint32_t reg(unsigned index) const { return registers_[index & 31]; }
  void set_reg(unsigned index, std::uint32_t value) {
    if ((index & 31) != 0) {
      registers_[index & 31] = value;
    }
  }
  [[nodiscard]] std::uint32_t system_register(unsigned index) const {
    switch (index) {
    case kEipc:
      return eipc_;
    case kEipsw:
      return eipsw_;
    case kFepc:
      return fepc_;
    case kFepsw:
      return fepsw_;
    case kEcr:
      return ecr_;
    case kPsw:
      return psw_;
    case kPir:
      return kKind == V810Kind::Nvc ? kNvcId : kV810Id;
    case kTkcw:
      return kTaskControl;
    case kChcw:
      return cache_on_ ? kCacheEnable : 0;
    case kAdtre:
      return trap_address_;
    case 29:
      return spare29_;
    case 30:
      return 4;
    case 31:
      return (spare31_ >> 31) != 0 ? 0U - spare31_ : spare31_;
    default:
      return 0;
    }
  }
  [[nodiscard]] bool halted() const { return halted_ || dead_; }
  // Whether the last step went into an interrupt.
  [[nodiscard]] bool interrupted() const { return interrupted_; }
  // Whether the next step begins an instruction, rather than going on with a string.
  [[nodiscard]] bool at_instruction() const { return string_words_ == 0 && !halted(); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("v810", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("pc", pc_);
      archive.sync("start", start_);
      archive.sync("psw", psw_);
      archive.sync("eipc", eipc_);
      archive.sync("eipsw", eipsw_);
      archive.sync("fepc", fepc_);
      archive.sync("fepsw", fepsw_);
      archive.sync("ecr", ecr_);
      archive.sync("trap_address", trap_address_);
      archive.sync("spare29", spare29_);
      archive.sync("spare31", spare31_);
      archive.sync("level", level_);
      archive.sync("nmi_line", nmi_line_);
      archive.sync("nmi_waiting", nmi_waiting_);
      archive.sync("halted", halted_);
      archive.sync("dead", dead_);
      archive.sync("last", last_);
      archive.sync("string_words", string_words_);
      archive.sync("string_code", string_code_);
      archive.sync("cache_on", cache_on_);
      archive.sync_array("cache_tags", std::span(tags_));
      archive.sync_array("cache_valid", std::span(valid_));
      archive.sync_array("cache_words", std::span(cache_));
    });
  }

private:
  enum class Last : std::uint8_t { Other, Load, Store, Out }; // what the instruction before did on the bus
  enum class Sum : std::uint8_t { Add, Subtract, Multiply, Divide };

  static constexpr std::uint32_t kPswBits = 0x000FF3FF;
  static constexpr std::uint32_t kResetVector = 0xFFFFFFF0;
  static constexpr std::uint32_t kResetCode = 0xFFF0;
  static constexpr std::uint32_t kDuplexedVector = 0xFFFFFFD0;
  static constexpr std::uint32_t kNmiCode = 0xFFD0;
  static constexpr std::uint32_t kAddressTrap = 0xFFC0;
  static constexpr std::uint32_t kTrap = 0xFFA0;
  static constexpr std::uint32_t kIllegal = 0xFF90;
  static constexpr std::uint32_t kDivideByZero = 0xFF80;
  static constexpr std::uint32_t kFloatVector = 0xFF60;
  static constexpr std::uint32_t kFirstInterrupt = 0xFE00;
  static constexpr std::uint32_t kNvcId = 0x5346;
  static constexpr std::uint32_t kV810Id = 0x8100;
  static constexpr std::uint32_t kTaskControl = 0xE0;
  static constexpr std::uint32_t kCacheClear = 1, kCacheEnable = 2, kCacheDump = 0x10, kCacheRestore = 0x20;
  static constexpr unsigned kLevelShift = 16;
  static constexpr int kInterruptClocks = 14;
  static constexpr int kIdleClocks = 1;
  static constexpr unsigned kLines = 128;
  static constexpr std::uint32_t kSignBit = 0x80000000;

  // ---- the program: 1K of cache, in lines of two words ----
  std::uint32_t fetch(int without_cache) {
    const std::uint32_t address = pc_;
    pc_ += 2;
    if (!cache_on_) {
      clocks_ += without_cache + link_.v810_wait(address, 2, V810Access::Fetch);
      return link_.v810_fetch(address);
    }
    const std::uint32_t line = address >> 3 & (kLines - 1);
    const std::uint32_t half = address >> 2 & 1;
    const std::uint32_t tag = address >> 10;
    if (tags_[line] != tag) {
      tags_[line] = tag;
      valid_[line] = 0;
    }
    std::uint32_t& word = cache_[line * 2 + half];
    if ((valid_[line] >> half & 1) == 0) {
      valid_[line] = static_cast<std::uint8_t>(valid_[line] | 1U << half);
      const std::uint32_t whole = address & ~3U;
      clocks_ += 2 + link_.v810_wait(whole, 4, V810Access::Fetch);
      word = link_.v810_fetch(whole) | link_.v810_fetch(whole + 2) << 16;
    }
    return word >> ((address & 2) * 8) & 0xFFFF;
  }
  void clear_cache(std::uint32_t first, std::uint32_t count) {
    for (std::uint32_t line = first; line < std::min(first + count, std::uint32_t{kLines}); ++line) {
      valid_[line] = 0;
    }
  }
  // The words of all lines, then their tags.
  void move_cache(std::uint32_t address, bool out) {
    constexpr unsigned kValidShift = 22;
    constexpr std::uint32_t kTagBits = (1U << kValidShift) - 1;
    const auto move = [&](std::uint32_t& word) {
      clocks_ += 2 + link_.v810_wait(address, 4, out ? V810Access::Write : V810Access::Read);
      if (out) {
        link_.v810_write(address, word, 4);
      } else {
        word = link_.v810_read(address, 4);
      }
      address += 4;
    };
    for (std::uint32_t& word : cache_) {
      move(word);
    }
    for (std::size_t line = 0; line < kLines; ++line) {
      std::uint32_t entry = tags_[line] | std::uint32_t{valid_[line]} << kValidShift;
      move(entry);
      tags_[line] = entry & kTagBits;
      valid_[line] = static_cast<std::uint8_t>(entry >> kValidShift & 3);
    }
  }
  void control_cache(std::uint32_t value) {
    cache_on_ = (value & kCacheEnable) != 0;
    if ((value & kCacheClear) != 0) {
      const std::uint32_t first = value >> 20;
      if (first < kLines) {
        clear_cache(first, std::min(value >> 8 & 0xFFF, std::uint32_t{kLines}));
      }
    } else if ((value & (kCacheDump | kCacheRestore)) != 0) {
      move_cache(value & ~0xFFU, (value & kCacheDump) != 0);
    }
  }

  // ---- exceptions ----
  [[nodiscard]] bool takes_interrupt() const {
    return level_ >= 0 && (psw_ & (kMasksInterrupts | kInException | kInDuplexed)) == 0 &&
           static_cast<std::uint32_t>(level_) >= (psw_ >> kLevelShift & 15);
  }
  void enter_interrupt() {
    halted_ = false;
    interrupted_ = true;
    string_words_ = 0;
    last_ = Last::Other;
    clocks_ += kInterruptClocks;
  }
  void take_interrupt() {
    const auto level = static_cast<std::uint32_t>(level_);
    const std::uint32_t code = kFirstInterrupt | level << 4;
    raise(code, code);
    psw_ = (psw_ & ~(15U << kLevelShift)) | std::min(level + 1, 15U) << kLevelShift;
    enter_interrupt();
  }
  void enter_duplexed(std::uint32_t code) {
    fepc_ = pc_;
    fepsw_ = psw_;
    ecr_ = (ecr_ & 0xFFFF) | code << 16;
    psw_ = (psw_ | kInDuplexed | kMasksInterrupts) & ~kTrapsAddress;
    pc_ = kDuplexedVector;
  }
  // To the routine at FFFF0000h + `vector`; the program goes on at pc_.
  void raise(std::uint32_t code, std::uint32_t vector) {
    constexpr std::uint32_t kHigh = 0xFFFF0000;
    if ((psw_ & kInDuplexed) != 0) { // a third: the chip leaves word and stops
      link_.v810_write(0, kHigh | code, 4);
      link_.v810_write(4, psw_, 4);
      link_.v810_write(8, pc_, 4);
      dead_ = true;
    } else if ((psw_ & kInException) != 0) {
      enter_duplexed(code);
    } else {
      eipc_ = pc_;
      eipsw_ = psw_;
      ecr_ = (ecr_ & kHigh) | code;
      psw_ = (psw_ | kInException | kMasksInterrupts) & ~kTrapsAddress;
      pc_ = kHigh | vector;
    }
  }
  // For what the instruction itself did wrong: it would start again.
  void refuse(std::uint32_t code, std::uint32_t vector) {
    pc_ = start_;
    raise(code, vector);
  }
  void refuse_float(std::uint32_t flag, std::uint32_t code) {
    psw_ |= flag;
    refuse(code, kFloatVector);
  }

  // ---- flags ----
  void set_flags(std::uint32_t mask, std::uint32_t flags) { psw_ = (psw_ & ~mask) | flags; }
  [[nodiscard]] static std::uint32_t sign_and_zero(std::uint32_t value) {
    return (value == 0 ? kZero : 0) | ((value & kSignBit) != 0 ? kNegative : 0);
  }
  [[nodiscard]] bool condition(std::uint32_t which) const {
    const bool less = ((psw_ & kNegative) != 0) != ((psw_ & kOverflow) != 0);
    bool met = false;
    switch (which & 7) {
    case 0:
      met = (psw_ & kOverflow) != 0;
      break;
    case 1:
      met = (psw_ & kCarry) != 0;
      break;
    case 2:
      met = (psw_ & kZero) != 0;
      break;
    case 3:
      met = (psw_ & (kZero | kCarry)) != 0;
      break;
    case 4:
      met = (psw_ & kNegative) != 0;
      break;
    case 5:
      met = true;
      break;
    case 6:
      met = less;
      break;
    default:
      met = less || (psw_ & kZero) != 0;
      break;
    }
    return met != ((which & 8) != 0);
  }

  // ---- sums ----
  std::uint32_t add(std::uint32_t left, std::uint32_t right) {
    const std::uint32_t sum = left + right;
    set_flags(kZero | kNegative | kOverflow | kCarry,
              sign_and_zero(sum) | (sum < left ? kCarry : 0) |
                  (((left ^ sum) & (right ^ sum) & kSignBit) != 0 ? kOverflow : 0));
    return sum;
  }
  std::uint32_t subtract(std::uint32_t left, std::uint32_t right) {
    const std::uint32_t rest = left - right;
    set_flags(kZero | kNegative | kOverflow | kCarry,
              sign_and_zero(rest) | (left < right ? kCarry : 0) |
                  (((left ^ right) & (left ^ rest) & kSignBit) != 0 ? kOverflow : 0));
    return rest;
  }
  std::uint32_t logic(std::uint32_t value) {
    set_flags(kZero | kNegative | kOverflow, sign_and_zero(value));
    return value;
  }
  std::uint32_t shifted(std::uint32_t value, bool carry) {
    set_flags(kZero | kNegative | kOverflow | kCarry, sign_and_zero(value) | (carry ? kCarry : 0));
    return value;
  }
  std::uint32_t shift_left(std::uint32_t value, std::uint32_t count) {
    return count == 0 ? shifted(value, false) : shifted(value << count, (value >> (32 - count) & 1) != 0);
  }
  std::uint32_t shift_right(std::uint32_t value, std::uint32_t count) {
    return count == 0 ? shifted(value, false) : shifted(value >> count, (value >> (count - 1) & 1) != 0);
  }
  std::uint32_t shift_arithmetic(std::uint32_t value, std::uint32_t count) {
    return count == 0 ? shifted(value, false)
                      : shifted(static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> count),
                                (value >> (count - 1) & 1) != 0);
  }
  // The upper half goes to r30, before the lower one, which may go there too.
  void finish_product(unsigned target, std::uint32_t high, std::uint32_t low, bool overflow) {
    set_reg(30, high);
    set_reg(target, low);
    set_flags(kZero | kNegative | kOverflow, sign_and_zero(low) | (overflow ? kOverflow : 0));
  }
  void multiply(unsigned target, std::uint32_t factor, bool with_sign) {
    clocks_ += 13;
    if (with_sign) {
      const std::int64_t product =
          std::int64_t{static_cast<std::int32_t>(registers_[target])} * static_cast<std::int32_t>(factor);
      const auto low = static_cast<std::int32_t>(product & 0xFFFFFFFF);
      finish_product(target, static_cast<std::uint32_t>(product >> 32 & 0xFFFFFFFF), static_cast<std::uint32_t>(low),
                     product != low);
    } else {
      const std::uint64_t product = std::uint64_t{registers_[target]} * factor;
      finish_product(target, static_cast<std::uint32_t>(product >> 32), static_cast<std::uint32_t>(product),
                     product >> 32 != 0);
    }
  }
  void divide(unsigned target, std::uint32_t divisor, bool with_sign) {
    clocks_ += with_sign ? 38 : 36;
    const std::uint32_t dividend = registers_[target];
    if (divisor == 0) {
      refuse(kDivideByZero, kDivideByZero);
    } else if (!with_sign) {
      finish_product(target, dividend % divisor, dividend / divisor, false);
    } else if (dividend == kSignBit && divisor == 0xFFFFFFFF) {
      finish_product(target, 0, dividend, true);
    } else {
      const auto left = static_cast<std::int32_t>(dividend);
      const auto right = static_cast<std::int32_t>(divisor);
      finish_product(target, static_cast<std::uint32_t>(left % right), static_cast<std::uint32_t>(left / right), false);
    }
  }

  // ---- memory ----
  [[nodiscard]] static std::uint32_t extend(std::uint32_t value, unsigned bits) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(value << (32 - bits)) >> (32 - bits));
  }
  void load(std::uint32_t code, int bytes, bool port) {
    const std::uint32_t address = operand_address(code, bytes);
    clocks_ += 3 - (last_ == Last::Load && !port ? 1 : 0) +
               link_.v810_wait(address, bytes, port ? V810Access::ReadPort : V810Access::Read);
    std::uint32_t value = port ? link_.v810_read_port(address, bytes) : link_.v810_read(address, bytes);
    if (bytes != 4 && !port) {
      value = extend(value, static_cast<unsigned>(bytes) * 8);
    }
    now_ = port ? Last::Other : Last::Load;
    set_reg(code >> 5, value);
  }
  void store(std::uint32_t code, int bytes, bool port) {
    const std::uint32_t address = operand_address(code, bytes);
    now_ = port ? Last::Out : Last::Store;
    clocks_ +=
        1 + (last_ == now_ ? 1 : 0) + link_.v810_wait(address, bytes, port ? V810Access::WritePort : V810Access::Write);
    const std::uint32_t value = reg(code >> 5);
    if (port) {
      link_.v810_write_port(address, value, bytes);
    } else {
      link_.v810_write(address, value, bytes);
    }
  }
  [[nodiscard]] std::uint32_t operand_address(std::uint32_t code, int bytes) {
    return (reg(code) + extend(fetch(2), 16)) & ~(static_cast<std::uint32_t>(bytes) - 1);
  }
  // Compare and exchange, in one go on the bus.
  void exchange(std::uint32_t code) {
    const std::uint32_t address = operand_address(code, 4);
    clocks_ += 26 + link_.v810_wait(address, 4, V810Access::Read) + link_.v810_wait(address, 4, V810Access::Write);
    const std::uint32_t lock = link_.v810_read(address, 4);
    const bool same = subtract(reg(code >> 5), lock) == 0;
    link_.v810_write(address, same ? reg(30) : lock, 4);
    set_reg(code >> 5, lock);
  }

  // ---- strings of bits: r30 and r27 the source, r29 and r26 the target, r28 the length ----
  std::uint32_t string_read(std::uint32_t address) {
    clocks_ += 2 + link_.v810_wait(address, 4, V810Access::Read);
    return link_.v810_read(address, 4);
  }
  // One word of it; the registers then say how to go on.
  void run_string(std::uint32_t code) {
    const std::uint32_t which = code & 31;
    if (which >= 16 || (which & 12) == 4) {
      refuse(kIllegal, kIllegal);
      return;
    }
    const std::uint32_t begin = pc_;
    const bool done = which < 8 ? search_string(which) : move_string(which);
    if (done) {
      string_words_ = 0;
      return;
    }
    // An interrupt has to come back to this instruction.
    pc_ = begin;
    string_code_ = code;
    ++string_words_;
  }
  bool search_string(std::uint32_t which) {
    const bool down = (which & 1) != 0;
    const std::uint32_t wanted = which >> 1 & 1;
    const std::uint32_t step = down ? 31 : 1; // of the bit's number, modulo 32
    const std::uint32_t edge = down ? 0 : 31;
    const std::uint32_t next = down ? 0U - 4 : 4;
    std::uint32_t bit = registers_[27] & 31;
    std::uint32_t address = registers_[30] & ~3U;
    if (registers_[28] == 0) {
      registers_[27] = bit;
      registers_[30] = address;
      psw_ |= kZero;
      clocks_ += down ? 15 : 13;
      pc_ = start_ + 2;
      return true;
    }
    const std::uint32_t word = string_read(address);
    ++clocks_;
    bool found = false;
    for (bool more = true; more && !found;) {
      found = (word >> bit & 1) == wanted;
      if (found) {
        // Back to the bit before.
        if (bit == (edge ^ 31)) {
          address -= next;
        }
        bit = (bit - step) & 31;
      } else {
        more = bit != edge;
        if (!more) {
          address += next;
        }
        bit = (bit + step) & 31;
        ++registers_[29];
        more = --registers_[28] != 0 && more;
      }
    }
    registers_[27] = bit;
    registers_[30] = address;
    if (!found && registers_[28] != 0) {
      return false;
    }
    set_flags(kZero, found ? 0 : kZero);
    clocks_ += (down && found ? 23 : (down ? 25 : 26)) + (string_words_ != 0 ? (down ? 17 : 9) : 0);
    pc_ = start_ + 2;
    return true;
  }
  bool move_string(std::uint32_t which) {
    std::uint32_t to_bit = registers_[26] & 31;
    std::uint32_t from_bit = registers_[27] & 31;
    std::uint32_t to = registers_[29] & ~3U;
    std::uint32_t from = registers_[30] & ~3U;
    std::uint32_t& length = registers_[28];
    const bool empty = length == 0;
    if (!empty) {
      std::uint32_t source = string_read(from);
      const std::uint32_t before = string_read(to);
      const std::uint32_t count = std::min(32 - to_bit, length);
      if (from_bit + count > 32) {
        source = source >> from_bit | string_read(from + 4) << (32 - from_bit);
      } else {
        source >>= from_bit;
      }
      if ((which & 4) != 0) {
        source = ~source;
      }
      source <<= to_bit;
      const std::uint32_t mask = (0xFFFFFFFFU >> (32 - count)) << to_bit;
      std::uint32_t after = source;
      switch (which & 3) {
      case 0:
        after = before | source;
        break;
      case 1:
        after = before & source;
        break;
      case 2:
        after = before ^ source;
        break;
      default:
        break;
      }
      clocks_ += 2 + link_.v810_wait(to, 4, V810Access::Write);
      link_.v810_write(to, (before & ~mask) | (after & mask), 4);
      length -= count;
      from += (from_bit + count) / 32 * 4;
      to += (to_bit + count) / 32 * 4;
      from_bit = (from_bit + count) & 31;
      to_bit = (to_bit + count) & 31;
    }
    registers_[26] = to_bit;
    registers_[27] = from_bit;
    registers_[29] = to;
    registers_[30] = from;
    if (length != 0) {
      return false;
    }
    clocks_ += empty ? 14 : 26 + (string_words_ != 0 ? 3 : 0);
    pc_ = start_ + 2;
    return true;
  }

  // ---- floating point, and what the NVC has beside it ----
  void float_flags(std::uint32_t result) {
    const bool zero = (result & ~kSignBit) == 0;
    set_flags(kZero | kNegative | kOverflow | kCarry,
              zero ? kZero : ((result & kSignBit) != 0 ? kNegative | kCarry : 0));
  }
  bool refuse_reserved(std::uint32_t left, std::uint32_t right) {
    if (!v810_reserved(left) && !v810_reserved(right)) {
      return false;
    }
    refuse_float(kFloatReserved, 0xFF60);
    return true;
  }
  void float_sum(unsigned target, std::uint32_t operand, Sum sum) {
    const std::uint32_t value = registers_[target];
    if (refuse_reserved(value, operand)) {
      return;
    }
    if (sum == Sum::Divide && (operand & ~kSignBit) == 0) {
      if ((value & ~kSignBit) == 0) {
        refuse_float(kFloatInvalid, 0xFF70);
      } else {
        refuse_float(kFloatByZero, 0xFF68);
      }
      return;
    }
    const V810Float result = sum == Sum::Add        ? v810_add(value, operand)
                             : sum == Sum::Subtract ? v810_subtract(value, operand)
                             : sum == Sum::Multiply ? v810_multiply(value, operand)
                                                    : v810_divide(value, operand);
    psw_ |= (result.inexact ? kFloatInexact : 0) | (result.underflow ? kFloatUnderflow : 0);
    set_reg(target, result.bits);
    float_flags(result.bits);
    if (result.overflow) {
      refuse_float(kFloatOverflow, 0xFF64);
    }
  }
  void float_to_integer(unsigned target, std::uint32_t operand, bool truncate) {
    if (refuse_reserved(operand, 0)) {
      return;
    }
    const auto result = v810_to_integer(operand, truncate);
    if (!result) {
      refuse_float(kFloatInvalid, 0xFF70);
      return;
    }
    psw_ |= result->inexact ? kFloatInexact : 0;
    set_reg(target, logic(result->value));
  }
  void execute_float(std::uint32_t code) {
    const std::uint32_t which = fetch(2) >> 10;
    const unsigned target = code >> 5 & 31;
    const std::uint32_t operand = reg(code);
    const std::uint32_t value = reg(target);
    switch (which) {
    case 0x00: // cmpf.s
      clocks_ += 10;
      if (!refuse_reserved(value, operand)) {
        const int order = v810_compare(value, operand);
        set_flags(kZero | kNegative | kOverflow | kCarry, order == 0 ? kZero : (order < 0 ? kNegative | kCarry : 0));
      }
      return;
    case 0x02: { // cvt.ws
      clocks_ += 16;
      const V810Float result = v810_from_integer(operand);
      psw_ |= result.inexact ? kFloatInexact : 0;
      set_reg(target, result.bits);
      float_flags(result.bits);
      return;
    }
    case 0x03: // cvt.sw
      clocks_ += 14;
      float_to_integer(target, operand, false);
      return;
    case 0x04:
      clocks_ += 24;
      float_sum(target, operand, Sum::Add);
      return;
    case 0x05:
      clocks_ += 26;
      float_sum(target, operand, Sum::Subtract);
      return;
    case 0x06:
      clocks_ += 27;
      float_sum(target, operand, Sum::Multiply);
      return;
    case 0x07:
      clocks_ += 44;
      float_sum(target, operand, Sum::Divide);
      return;
    case 0x0B: // trnc.sw
      clocks_ += 14;
      float_to_integer(target, operand, true);
      return;
    default:
      break;
    }
    if constexpr (kKind == V810Kind::Nvc) {
      switch (which) {
      case 0x08: // xb
        clocks_ += 6;
        set_reg(target, (value & 0xFFFF0000) | (value & 0xFF) << 8 | (value >> 8 & 0xFF));
        return;
      case 0x09: // xh
        clocks_ += 1;
        set_reg(target, std::rotl(value, 16));
        return;
      case 0x0A: // rev
        clocks_ += 22;
        set_reg(target, reversed(operand));
        return;
      case 0x0C: // mpyhw: the second factor has 17 bits
        clocks_ += 9;
        set_reg(target, value * extend(operand & 0x1FFFF, 17));
        return;
      default:
        break;
      }
    }
    clocks_ += 1;
    refuse(kIllegal, kIllegal);
  }
  [[nodiscard]] static std::uint32_t reversed(std::uint32_t value) {
    std::uint32_t result = 0;
    for (int bit = 0; bit < 32; ++bit) {
      result = result << 1 | (value >> bit & 1);
    }
    return result;
  }

  // ---- system registers ----
  void write_system_register(unsigned index, std::uint32_t value) {
    switch (index) {
    case kEipc:
      eipc_ = value & ~1U;
      break;
    case kEipsw:
      eipsw_ = value & kPswBits;
      break;
    case kFepc:
      fepc_ = value & ~1U;
      break;
    case kFepsw:
      fepsw_ = value & kPswBits;
      break;
    case kPsw:
      psw_ = value & kPswBits;
      break;
    case kChcw:
      control_cache(value);
      break;
    case kAdtre:
      trap_address_ = value & ~1U;
      break;
    case 29:
      spare29_ = value;
      break;
    case 31:
      spare31_ = value;
      break;
    default:
      break;
    }
  }

  // ---- the instructions ----
  void execute(std::uint32_t code) {
    const std::uint32_t operation = code >> 10;
    const unsigned target = code >> 5 & 31;
    const std::uint32_t immediate = extend(code & 31, 5);
    if (operation >> 3 == 4) { // a branch
      if (condition(code >> 9 & 15)) {
        pc_ = start_ + (extend(code & 0x1FF, 9) & ~1U);
        clocks_ += 3;
      } else {
        clocks_ += 1;
      }
      return;
    }
    if (operation < 0x10) {
      execute_registers(operation, target, reg(code));
      return;
    }
    switch (operation) {
    case 0x10: // mov
      clocks_ += 1;
      set_reg(target, immediate);
      break;
    case 0x11: // add
      clocks_ += 1;
      set_reg(target, add(reg(target), immediate));
      break;
    case 0x12: // setf
      clocks_ += 1;
      set_reg(target, condition(code & 15) ? 1 : 0);
      break;
    case 0x13: // cmp
      clocks_ += 1;
      subtract(reg(target), immediate);
      break;
    case 0x14:
      clocks_ += 1;
      set_reg(target, shift_left(reg(target), code & 31));
      break;
    case 0x15:
      clocks_ += 1;
      set_reg(target, shift_right(reg(target), code & 31));
      break;
    case 0x17:
      clocks_ += 1;
      set_reg(target, shift_arithmetic(reg(target), code & 31));
      break;
    case 0x18: // trap
      clocks_ += 15;
      raise(kTrap | (code & 31), kTrap | (code & 16));
      break;
    case 0x19: { // reti
      clocks_ += 10;
      const bool duplexed = (psw_ & kInDuplexed) != 0;
      pc_ = duplexed ? fepc_ : eipc_;
      psw_ = duplexed ? fepsw_ : eipsw_;
      break;
    }
    case 0x1A: // halt
      clocks_ += 1;
      halted_ = true;
      break;
    case 0x1C: // ldsr
      clocks_ += 8;
      write_system_register(code & 31, reg(target));
      break;
    case 0x1D: // stsr
      clocks_ += 8;
      set_reg(target, system_register(code & 31));
      break;
    case 0x1F:
      pc_ = start_;
      run_string(code);
      break;
    case 0x3E:
      execute_float(code);
      break;
    default:
      if (operation >= 0x28) {
        execute_long(operation, code);
      } else if (kKind == V810Kind::Nvc && (operation == 0x16 || operation == 0x1E)) { // cli, sei
        clocks_ += 12;
        set_flags(kMasksInterrupts, operation == 0x1E ? kMasksInterrupts : 0);
      } else {
        clocks_ += 1;
        refuse(kIllegal, kIllegal);
      }
      break;
    }
  }
  void execute_registers(std::uint32_t operation, unsigned target, std::uint32_t operand) {
    const std::uint32_t value = registers_[target];
    if (operation >= 8 && operation <= 11) {
      const bool with_sign = (operation & 2) == 0;
      if ((operation & 1) == 0) {
        multiply(target, operand, with_sign);
      } else {
        divide(target, operand, with_sign);
      }
      return;
    }
    clocks_ += operation == 6 ? 3 : 1;
    switch (operation) {
    case 0x00:
      set_reg(target, operand);
      break;
    case 0x01:
      set_reg(target, add(value, operand));
      break;
    case 0x02:
      set_reg(target, subtract(value, operand));
      break;
    case 0x03:
      subtract(value, operand);
      break;
    case 0x04:
      set_reg(target, shift_left(value, operand & 31));
      break;
    case 0x05:
      set_reg(target, shift_right(value, operand & 31));
      break;
    case 0x06: // jmp
      pc_ = operand & ~1U;
      break;
    case 0x07:
      set_reg(target, shift_arithmetic(value, operand & 31));
      break;
    case 0x0C:
      set_reg(target, logic(value | operand));
      break;
    case 0x0D:
      set_reg(target, logic(value & operand));
      break;
    case 0x0E:
      set_reg(target, logic(value ^ operand));
      break;
    default:
      set_reg(target, logic(~operand));
      break;
    }
  }
  void execute_long(std::uint32_t operation, std::uint32_t code) {
    const unsigned target = code >> 5 & 31;
    switch (operation) {
    case 0x28: // movea
      clocks_ += 1;
      set_reg(target, reg(code) + extend(fetch(2), 16));
      break;
    case 0x29: // addi
      clocks_ += 1;
      set_reg(target, add(reg(code), extend(fetch(2), 16)));
      break;
    case 0x2A:   // jr
    case 0x2B: { // jal
      clocks_ += 3;
      const std::uint32_t distance = extend((code & 0x3FF) << 16 | fetch(2), 26);
      if (operation == 0x2B) {
        set_reg(31, start_ + 4);
      }
      pc_ = (start_ + distance) & ~1U;
      break;
    }
    case 0x2C: // ori
      clocks_ += 1;
      set_reg(target, logic(reg(code) | fetch(2)));
      break;
    case 0x2D: // andi
      clocks_ += 1;
      set_reg(target, logic(reg(code) & fetch(2)));
      break;
    case 0x2E: // xori
      clocks_ += 1;
      set_reg(target, logic(reg(code) ^ fetch(2)));
      break;
    case 0x2F: // movhi
      clocks_ += 1;
      set_reg(target, reg(code) + (fetch(2) << 16));
      break;
    case 0x30:
    case 0x31:
    case 0x33:
      load(code, 1 << std::min(operation & 3, 2U), false);
      break;
    case 0x34:
    case 0x35:
    case 0x37:
      store(code, 1 << std::min(operation & 3, 2U), false);
      break;
    case 0x38:
    case 0x39:
    case 0x3B:
      load(code, 1 << std::min(operation & 3, 2U), true);
      break;
    case 0x3A: // caxi
      exchange(code);
      break;
    case 0x3C:
    case 0x3D:
    case 0x3F:
      store(code, 1 << std::min(operation & 3, 2U), true);
      break;
    default: // 32h and 36h
      clocks_ += 1;
      refuse(kIllegal, kIllegal);
      break;
    }
  }

  Link& link_;
  std::array<std::uint32_t, 32> registers_{}; // the first stays zero
  std::uint32_t pc_ = kResetVector;
  std::uint32_t start_ = kResetVector; // of the instruction
  std::uint32_t psw_ = kInDuplexed;
  std::uint32_t eipc_ = 0;
  std::uint32_t eipsw_ = 0;
  std::uint32_t fepc_ = 0;
  std::uint32_t fepsw_ = 0;
  std::uint32_t ecr_ = kResetCode;
  std::uint32_t trap_address_ = 0;
  std::uint32_t spare29_ = 0; // two registers that NEC says nothing of
  std::uint32_t spare31_ = 0;

  int clocks_ = 0; // of this step
  int level_ = kNoInterrupt;
  bool nmi_line_ = false;
  bool nmi_waiting_ = false;
  bool halted_ = false;
  bool dead_ = false; // after a third exception, until a reset
  bool interrupted_ = false;
  Last last_ = Last::Other;
  Last now_ = Last::Other;
  int string_words_ = 0; // done of a string that isn't finished
  std::uint32_t string_code_ = 0;

  bool cache_on_ = false;
  std::array<std::uint32_t, kLines> tags_{};
  std::array<std::uint8_t, kLines> valid_{}; // a bit for each word
  std::array<std::uint32_t, std::size_t{kLines} * 2> cache_{};
};

} // namespace vitrine::devices
