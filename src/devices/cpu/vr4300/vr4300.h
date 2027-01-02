// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/cpu
// (ISC, licenses/ares-ISC.txt)

#pragma once

#include "devices/cpu/vr4300/vr4300_float.h"
#include "devices/cpu/vr4300/vr4300_recompiler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>

namespace vitrine::devices {

// In the processor's own clocks.
struct Vr4300Timing {
  std::uint32_t code_line = 48; // 32 bytes of code from memory
  std::uint32_t data_line = 40; // 16 bytes of data, either way
};

// NEC's VR4300 (README.md). `Link` is the machine, with physical addresses and words as numbers:
//
//   bool read_line(std::uint32_t address, std::span<std::uint32_t> words)          for the caches: 4 or 8 words; false
//   void write_line(std::uint32_t address, std::span<const std::uint32_t> words)   where nothing answers
//   std::uint64_t read(std::uint32_t address, int size)                            past the caches: 1, 2, 4 or 8 bytes
//   void write(std::uint32_t address, int size, std::uint64_t value)
//   bool peek_line(std::uint32_t address, std::span<std::uint32_t> words)          the same as read_line(), but only to
//                                                                                  look: nothing may come of it
//
// `value` has more than `size` bytes in it: the processor puts the whole register on the bus, and some chips take it.
//
// An access past the caches costs what the machine says with stall(). The machine calls run() for a stretch of time,
// and end_run() from inside an access that makes an earlier event.
template <class Link>
class Vr4300 {
public:
  explicit Vr4300(Link& link, Vr4300Timing timing = {}) : link_(link), timing_(timing) { reset(); }

  // Cold console power starts a fresh clock and selects a deterministic
  // pattern for registers which retain their values on the reset pin.
  void power_on();
  void reset();
  // The NMI pin, which is the console's reset button.
  void nmi();
  // Until clocks() is at least `until`: an instruction is never split.
  void run(std::uint64_t until);
  void end_run(std::uint64_t at) {
    target_ = std::min(target_, at);
    limit_ = std::min(limit_, at);
  }
  void stall(std::uint32_t clocks) { clocks_ += clocks; }
  // The bus never answers: nothing more happens until a reset.
  void hang() {
    hung_ = true;
    limit_ = 0;
  }
  [[nodiscard]] std::uint64_t clocks() const { return clocks_; }
  // One of the five pins, INT0 to INT4.
  void set_interrupt(int pin, bool on) {
    const std::uint64_t bit = std::uint64_t{0x400} << pin;
    system_[kCause] = on ? system_[kCause] | bit : system_[kCause] & ~bit;
    limit_ = 0;
  }

  [[nodiscard]] std::uint64_t pc() const { return pc_; }
  void set_pc(std::uint64_t address) { go_to(address); }
  [[nodiscard]] std::uint64_t gpr(int index) const { return r_[static_cast<std::size_t>(index)]; }
  void set_gpr(int index, std::uint64_t value) { r_[static_cast<std::size_t>(index)] = index != 0 ? value : 0; }
  [[nodiscard]] std::uint64_t fpr(int index) const { return f_[static_cast<std::size_t>(index)]; }
  void set_fpr(int index, std::uint64_t value) { f_[static_cast<std::size_t>(index)] = value; }
  [[nodiscard]] std::uint64_t lo() const { return lo_; }
  [[nodiscard]] std::uint64_t hi() const { return hi_; }
  [[nodiscard]] std::uint32_t float_control() const { return control_; }
  // Coprocessor 0's registers, as a program reads and writes them.
  [[nodiscard]] std::uint64_t system(int index) const;
  void set_system(int index, std::uint64_t value);
  // Where an address of the program leads, for tools: nothing changes. False where it leads nowhere.
  [[nodiscard]] bool where(std::uint64_t address, std::uint32_t& physical) const;

  void sync_state(emu::StateArchive& archive);

  // Code made at run time in the interpreter's place, with the same results. Without a way to do that here, it stays
  // off. Not while run() is at work.
  void use_recompiler(bool on);
  [[nodiscard]] bool has_recompiler() const { return recompiler_ != nullptr; }

private:
  friend class Vr4300Recompiler<Link>;

  enum System : std::uint8_t {
    kIndex = 0,
    kRandom = 1,
    kEntryLo0 = 2,
    kEntryLo1 = 3,
    kContext = 4,
    kPageMask = 5,
    kWired = 6,
    kBadAddress = 8,
    kCount = 9,
    kEntryHi = 10,
    kCompare = 11,
    kStatus = 12,
    kCause = 13,
    kEpc = 14,
    kRevision = 15,
    kConfig = 16,
    kLinked = 17,
    kWatchLo = 18,
    kWatchHi = 19,
    kExtendedContext = 20,
    kParity = 26,
    kCacheError = 27,
    kTagLo = 28,
    kTagHi = 29,
    kErrorEpc = 30,
  };
  // The status register.
  static constexpr std::uint32_t kIe = 0x01, kExl = 0x02, kErl = 0x04, kUserWide = 0x20, kSupervisorWide = 0x40,
                                 kKernelWide = 0x80, kSoftReset = 0x00100000, kShutdown = 0x00200000,
                                 kBootVectors = 0x00400000, kReverse = 0x02000000, kAllFloats = 0x04000000,
                                 kUse0 = 0x10000000, kUse1 = 0x20000000, kUse2 = 0x40000000;
  static constexpr std::uint32_t kTimerPending = 0x8000;
  enum Code : std::uint8_t {
    kInterrupt = 0,
    kModified = 1,
    kLoadMiss = 2,
    kStoreMiss = 3,
    kLoadAddress = 4,
    kStoreAddress = 5,
    kSystemCall = 8,
    kBreakpoint = 9,
    kReserved = 10,
    kNoCoprocessor = 11,
    kArithmeticOverflow = 12,
    kTrap = 13,
    kFloatingPoint = 15,
  };
  enum class Access : std::uint8_t { kFetch, kLoad, kStore };
  enum class Mode : std::uint8_t { kKernel, kSupervisor, kUser };
  enum class Segment : std::uint8_t { kNone, kMapped, kCached, kDirect, kCachedWide, kDirectWide };

  struct Physical {
    std::uint32_t address = 0;
    bool cached = false;
  };
  struct Entry { // of the translation table
    std::uint64_t high = 0;
    std::uint32_t mask = 0;
    std::array<std::uint32_t, 2> low{};
  };
  // What a page of 4K leads to, so that the table isn't searched each time. Not part of the state.
  struct Page {
    std::uint64_t page = ~std::uint64_t{0};
    std::uint32_t physical = 0;
    bool cached = false;
    bool writable = false;
  };

  void step();
  void execute(std::uint32_t op);
  void special(std::uint32_t op);
  void register_immediate(std::uint32_t op);
  void system_control(std::uint32_t op);
  void floating_point(std::uint32_t op);
  template <class Bits>
  void float_operation(std::uint32_t op);
  template <class Bits>
  [[nodiscard]] vr4300::FloatResult float_result(std::uint32_t op) const;
  [[nodiscard]] vr4300::FloatResult float_result_from_integer(std::uint32_t op) const;
  [[nodiscard]] static std::uint32_t float_clocks(std::uint32_t op);
  void coprocessor2(std::uint32_t op);
  void cache_operation(std::uint32_t op);

  // Addresses.
  void refresh_mode();
  void forget_pages() {
    pages_.fill({});
    if (recompiler_ != nullptr) {
      recompiler_->forget_lines();
    }
  }
  [[nodiscard]] Segment segment(std::uint64_t address) const;
  template <Access kAccess>
  bool translate(std::uint64_t address, std::uint32_t align, Physical& to);
  template <Access kAccess>
  bool mapped(std::uint64_t address, Physical& to);
  [[nodiscard]] bool matches(const Entry& entry, std::uint64_t address) const;
  bool address_error(std::uint64_t address, bool store);
  void note_address(std::uint64_t address);

  // Memory.
  // The code line for an address, the data line's first word; both are read when they aren't there.
  std::span<std::uint32_t, 8> code_line(std::uint64_t address, std::uint32_t physical);
  std::uint32_t* data_line(std::uint64_t address, std::uint32_t physical);
  void fill_code(std::uint64_t address, std::uint32_t physical);
  void write_back(std::size_t line);
  // A line's label: the address's upper twenty bits, and 1 when it is valid. An address that the first segment can't
  // reach has 8 as well, for the code that is made at run time.
  [[nodiscard]] static std::uint32_t label(std::uint32_t physical) {
    return (physical & kTagMask) | (physical >= 0x20000000 ? 9u : 1u);
  }
  void set_code_tag(std::size_t line, std::uint32_t tag) {
    code_tags_[line] = tag;
    if (recompiler_ != nullptr) {
      recompiler_->line_changed(line);
    }
  }
  [[nodiscard]] std::uint64_t load_from(std::uint64_t address, Physical from, int size);
  void store_to(std::uint64_t address, Physical to, int size, std::uint64_t value);
  // `count` bytes from the place `first` of the eight at the address, taken from the same places of `value`.
  void store_some(std::uint64_t address, Physical to, int first, int count, std::uint64_t value);
  template <int kSize>
  bool load(std::uint64_t address, std::uint64_t& value);
  template <int kSize>
  bool store(std::uint64_t address, std::uint64_t value);
  void load_left(std::uint32_t op, int size);
  void load_right(std::uint32_t op, int size);
  void store_part(std::uint32_t op, int size, bool left);

  // Control.
  void go_to(std::uint64_t address) {
    pc_ = next_ = address;
    after_ = address + 4;
    delay_ = next_delay_ = false;
  }
  void branch(bool taken, std::uint64_t target) {
    next_delay_ = true;
    if (taken) {
      after_ = target;
    }
  }
  // One that skips its delay slot when it isn't taken.
  void branch_likely(bool taken, std::uint64_t target) {
    if (taken) {
      branch(true, target);
    } else {
      next_ += 4;
      after_ = next_ + 4;
    }
  }
  void exception(Code code, unsigned coprocessor = 0, bool miss = false);
  [[nodiscard]] bool wants_interrupt() const {
    const std::uint64_t status = system_[kStatus];
    return (status & (kIe | kExl | kErl)) == kIe && (system_[kCause] & status & 0xFF00) != 0;
  }
  [[nodiscard]] bool may_do_wide() const { return mode_ == Mode::kKernel || wide_; }
  [[nodiscard]] bool may_use_system();
  [[nodiscard]] bool may_use_wide();
  [[nodiscard]] bool may_use_float();
  void float_unimplemented();
  // False where an exception is taken instead.
  bool raise(std::uint32_t raised);
  void arithmetic(vr4300::FloatResult result, unsigned to, std::uint32_t clocks);
  void write_table(std::uint32_t index);

  [[nodiscard]] std::uint64_t half_count() const { return (clocks_ + count_base_) & kCountMask; }
  void set_half_count(std::uint64_t value) {
    count_base_ = (value - clocks_) & kCountMask;
    schedule_timer();
  }
  void schedule_timer() {
    const std::uint64_t left = ((system_[kCompare] << 1) - half_count()) & kCountMask;
    timer_at_ = clocks_ + (left != 0 ? left : kCountMask + 1);
    limit_ = 0;
  }
  [[nodiscard]] std::uint32_t random() const;

  [[nodiscard]] static std::uint64_t extend(std::uint32_t value) {
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(value)));
  }
  [[nodiscard]] static std::uint64_t immediate(std::uint32_t op) {
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int16_t>(op)));
  }
  [[nodiscard]] std::uint64_t branch_target(std::uint32_t op) const { return next_ + (immediate(op) << 2); }
  void put(unsigned index, std::uint64_t value) {
    if (index != 0) {
      r_[index] = value;
    }
  }
  // With half of the registers (the status register's FR bit off), an operand's odd number is its even neighbour's.
  [[nodiscard]] unsigned first_operand(unsigned index) const { return all_floats() ? index : index & ~1u; }
  [[nodiscard]] bool all_floats() const { return (system_[kStatus] & kAllFloats) != 0; }

  static constexpr std::uint64_t kCountMask = (std::uint64_t{1} << 33) - 1;
  static constexpr std::uint32_t kTagMask = 0xFFFFF000u;

  Link& link_;
  Vr4300Timing timing_;

  // The state, in one piece for the code that is made at run time.
  std::array<std::uint64_t, 32> r_{};
  std::array<std::uint64_t, 32> f_{};
  std::uint64_t lo_ = 0;
  std::uint64_t hi_ = 0;
  std::uint64_t pc_ = 0;    // of this instruction
  std::uint64_t next_ = 0;  // of the one after it
  std::uint64_t after_ = 0; // and of the one after that
  std::uint64_t clocks_ = 0;
  std::uint32_t control_ = 0;
  bool delay_ = false; // this instruction is in a branch's delay slot
  bool next_delay_ = false;
  bool linked_ = false;
  bool hung_ = false;
  std::array<std::uint64_t, 32> system_{};
  std::uint64_t last_written_ = 0; // to any register of coprocessor 0: those that aren't there give it back
  std::uint64_t latch2_ = 0;       // coprocessor 2, which isn't there, still has one
  std::uint64_t count_base_ = 0;
  std::uint64_t timer_at_ = 0;
  std::array<Entry, 32> table_{};
  std::array<std::uint32_t, 512> code_tags_{};
  std::array<std::uint32_t, 512> data_tags_{};
  std::array<std::uint32_t, 512> data_dirty_{};
  std::array<std::uint32_t, 512 * 8> code_{};
  std::array<std::uint32_t, 512 * 4> data_{};

  // Follows from the rest.
  Mode mode_ = Mode::kKernel;
  bool wide_ = false; // addresses of 64 bits
  bool little_ = false;
  std::uint64_t target_ = 0;
  std::uint64_t limit_ = 0;
  std::array<Page, 64> pages_{};
  std::uint32_t context_ = 0; // what the code that is made at run time depends on
  std::uint64_t jump_to_ = 0; // where such code goes after a delay slot
  std::unique_ptr<Vr4300Recompiler<Link>> recompiler_;
};

} // namespace vitrine::devices

#include "devices/cpu/vr4300/vr4300.inl"
#include "devices/cpu/vr4300/vr4300_recompiler.inl"
