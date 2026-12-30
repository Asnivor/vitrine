// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The registers of an ARM7TDMI and their banks.
class Arm7State {
public:
  static constexpr std::uint32_t kNegative = 0x80000000;
  static constexpr std::uint32_t kZero = 0x40000000;
  static constexpr std::uint32_t kCarry = 0x20000000;
  static constexpr std::uint32_t kOverflow = 0x10000000;
  static constexpr std::uint32_t kIrqDisable = 0x80;
  static constexpr std::uint32_t kFiqDisable = 0x40;
  static constexpr std::uint32_t kThumb = 0x20;
  static constexpr std::uint32_t kMode = 0x1F;

  static constexpr std::uint32_t kUserMode = 0x10;
  static constexpr std::uint32_t kFiqMode = 0x11;
  static constexpr std::uint32_t kIrqMode = 0x12;
  static constexpr std::uint32_t kSupervisorMode = 0x13;
  static constexpr std::uint32_t kAbortMode = 0x17;
  static constexpr std::uint32_t kUndefinedMode = 0x1B;
  static constexpr std::uint32_t kSystemMode = 0x1F;

  // The address of the instruction that comes next; the others as they are.
  [[nodiscard]] std::uint32_t pc() const { return r_[kPc] - 2 * size(); }
  [[nodiscard]] std::uint32_t reg(unsigned index) const { return index == kPc ? pc() : r_[index]; }
  [[nodiscard]] std::uint32_t cpsr() const { return cpsr_; }
  [[nodiscard]] std::uint32_t spsr() const { return spsr_[bank_of(cpsr_)]; }
  [[nodiscard]] bool thumb() const { return (cpsr_ & kThumb) != 0; }
  // The word that was fetched last, which a bus without a driver still holds.
  [[nodiscard]] std::uint32_t prefetched() const { return pipe_[1].word; }

  void sync_state(emu::StateArchive& archive);

protected:
  static constexpr unsigned kStack = 13;
  static constexpr unsigned kLink = 14;
  static constexpr unsigned kPc = 15;

  struct Fetched {
    std::uint32_t word = 0;
    bool aborted = false;
  };

  [[nodiscard]] std::uint32_t size() const { return thumb() ? 2 : 4; }
  // 0: user and system, which have no saved status; then FIQ, IRQ, supervisor, abort, undefined
  [[nodiscard]] static unsigned bank_of(std::uint32_t psr);
  void change_bank(std::uint32_t mode); // the registers alone, before the status changes
  [[nodiscard]] std::uint32_t& user_reg(unsigned index);

  std::array<std::uint32_t, 16> r_{}; // R15 is two instructions ahead of the one that runs
  std::uint32_t cpsr_ = kSupervisorMode | kIrqDisable | kFiqDisable;
  std::array<std::uint32_t, 6> spsr_{};
  std::array<std::array<std::uint32_t, 2>, 6> banked_{}; // R13 and R14 of each
  std::array<std::uint32_t, 5> fiq_high_{};              // R8 to R12, whichever set isn't in use
  std::array<Fetched, 2> pipe_{};
};

// The ARM7TDMI, little-endian, of architecture 4T (README.md has the sources). It runs an instruction at a time, and the
// Link has the memory and the time:
//
//   std::uint32_t arm7_fetch(address, bool thumb, bool sequential)      a word, or a halfword in the low bits
//   std::uint32_t arm7_read(address, unsigned bytes, bool sequential)   1, 2 or 4 bytes, from an address that fits
//   void arm7_write(address, value, unsigned bytes, bool sequential)
//   void arm7_idle(int cycles)                                          cycles without the bus
//
// Any of the first three may call abort(), the ABORT pin.
template <class Link>
class Arm7Tdmi : public Arm7State {
public:
  explicit Arm7Tdmi(Link& link) : link_(link) {}

  void reset();
  // One instruction, or the interrupt that comes before it.
  void step() {
    accept();
    execute();
  }
  // The two halves, for a debugger that looks in between. True: an interrupt was taken.
  bool accept();
  void execute();

  void set_irq(bool level) { irq_ = level; }
  void set_fiq(bool level) { fiq_ = level; }
  void abort() { aborted_ = true; }

  // For a debugger, between two instructions.
  void set_register(unsigned index, std::uint32_t value);
  void set_cpsr(std::uint32_t value);

private:
  struct Operand {
    std::uint32_t value;
    bool carry;
  };

  // ---- the flags ----
  [[nodiscard]] bool carry() const { return (cpsr_ & kCarry) != 0; }
  [[nodiscard]] bool passes(std::uint32_t condition) const;
  void set_nz(std::uint32_t value) {
    cpsr_ = (cpsr_ & ~(kNegative | kZero)) | (value & kNegative) | (value == 0 ? kZero : 0);
  }
  void set_logical(std::uint32_t value, bool carry) {
    set_nz(value);
    cpsr_ = (cpsr_ & ~kCarry) | (carry ? kCarry : 0);
  }
  std::uint32_t add(std::uint32_t a, std::uint32_t b, std::uint32_t carry, bool set);
  std::uint32_t subtract(std::uint32_t a, std::uint32_t b, std::uint32_t carry, bool set) {
    return add(a, ~b, carry, set);
  }

  // ---- the pipeline ----
  Fetched fetch(std::uint32_t address, bool sequential);
  void refill(std::uint32_t address);
  void branch(std::uint32_t address); // in the state it is in
  void write_status(std::uint32_t value);
  void restore_status();
  void enter(std::uint32_t vector, std::uint32_t mode, std::uint32_t link);

  // ---- data ----
  std::uint32_t load(std::uint32_t address, unsigned bytes, bool is_signed);
  void store(std::uint32_t address, std::uint32_t value, unsigned bytes);
  void load_register(unsigned index, std::uint32_t value); // the end of a load: an idle cycle, and a jump if it is R15
  bool data_abort();                                       // true: the access was refused, and the exception entered
  void multiply_time(std::uint32_t factor, bool is_signed);

  // ---- ARM ----
  void arm(std::uint32_t op);
  [[nodiscard]] Operand shifted(std::uint32_t op);
  [[nodiscard]] Operand shift(unsigned kind, std::uint32_t value, unsigned amount) const;
  void data_processing(std::uint32_t op);
  void status_transfer(std::uint32_t op);
  void multiply(std::uint32_t op);
  void swap(std::uint32_t op);
  void single(std::uint32_t op);
  void halfword(std::uint32_t op);
  void multiple(std::uint32_t op);
  void transfer(std::uint32_t list, unsigned base, std::uint32_t op);

  // ---- Thumb ----
  void thumb_instruction(std::uint32_t op);
  void thumb_shift(std::uint32_t op);
  void thumb_immediate(std::uint32_t op);
  void thumb_alu(std::uint32_t op);
  void thumb_high(std::uint32_t op);
  void thumb_memory(std::uint32_t op);
  void thumb_flow(std::uint32_t op);

  Link& link_;
  bool irq_ = false;
  bool fiq_ = false;
  bool aborted_ = false;
  bool flushed_ = false;    // this instruction went somewhere else
  bool sequential_ = true;  // the next fetch follows the one before on the bus
};

} // namespace vitrine::devices

#include "devices/cpu/arm/arm7tdmi.inl"
