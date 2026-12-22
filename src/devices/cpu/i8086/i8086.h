// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2025-2026 Andrew Jenner, Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_808X/GeneratedCpu.h @ 8b6cb28 (github.com/dbalsom/XTCE-Blue): the bus
//   interface unit's rules, the loader's and interrupts' timing, and the ALU's undefined flags
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The execution unit written as C++ routines instead of a microcode interpreter (no microcode image), a step that
//   ends at the instruction boundary, HOLD/HLDA, savestates, the bus as a Link template.

#pragma once

#include "devices/cpu/x86/x86_common.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Intel's 8086 and 8088, clock by clock: the IBM PC and XT, their compatibles, and the early PC-98s.
//
// The chip is two machines. The bus interface unit (BIU) runs the bus (T1-T4, with Tw while READY is low, and Ti) and
// keeps the prefetch queue full; the execution unit (EU) takes opcodes from the queue and asks the BIU for its operands.
// What an instruction costs depends on both, so both are modelled every clock: next_clock() ends one clock and starts
// the next, and the EU's routines (i8086_execute.inl) call it once for each step the real EU's microcode takes. The
// steps follow Andrew Jenner's published disassembly of the 8086 microcode; the comments give its line numbers.
//
// kWordBus is the only difference between the two parts: the 8086 has a 16-bit bus and a 6-byte queue it refills by the
// word, the 8088 an 8-bit bus and a 4-byte queue.
//
// step() runs one instruction, or one iteration of a repeated string instruction, or one clock while halted, and
// returns at the instruction boundary: the registers are final and the next opcode has already left the queue. All of the
// CPU is in its members there, so a state can be saved between any two steps.
//
// Link is the machine's bus, called directly:
//
//   void bus_start(x86::BusCycle kind, std::uint32_t address, bool word);  // T1: the address is latched (ALE)
//   bool ready();                                                          // READY, sampled in T3 and every Tw
//   std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool word);  // the end of T3 or the last Tw
//   void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word);  // T4
//   void tick();                                                           // the end of every clock
//
// A fetch reads with kFetch, an interrupt acknowledge with kInterruptAcknowledge (twice; the second gives the vector).
// A word transfer is only made at even addresses of the 8086. Addresses are 20 bits (16 for ports). Optional members:
//
//   void instruction_start(std::uint16_t cs, std::uint16_t ip, bool interrupt);  // before each instruction runs; its
//                                          // address, and whether an interrupt was just taken (a handler's first)
//   void lock(bool active);                                                // the LOCK pin
//   void escape(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address);  // ESC: the 8087's instruction; the
//                                          // physical address of the operand's first word (already read by the CPU)
//   void trace_clock(const I8086Clock& clock);                             // the pins, each clock, before tick()
//
// Lines in: set_intr, set_nmi, set_busy (TEST#, the 8087's BUSY), set_hold. They are sampled at the next clock, as the
// pins are.

// The bus pins during one clock, for tests and logic analysers.
struct I8086Clock {
  enum TState : std::uint8_t { kIdle, kT1, kT2, kT3, kT4, kWait };
  TState t_state = kIdle;
  bool ale = false;
  bool ready = true;
  bool lock = false;
  bool word = false;            // T1: BHE# low at an even address
  std::uint32_t address = 0;    // valid with ALE
  x86::BusCycle status = x86::BusCycle::kPassive; // S2:S0
  std::uint8_t segment = 0;     // S4:S3 (ES, SS, CS or none, DS) from T2 to T4
  std::uint16_t data = 0;       // the byte or word moved, at the end of T3 or the last Tw
  bool data_valid = false;
  std::uint8_t queue_status = 0; // QS1:QS0: 1 first byte, 2 flushed, 3 a later byte (of the clock before)
  std::uint8_t queue_byte = 0;
};

template <class Link, bool kWordBus>
class I808x {
public:
  static constexpr int kQueueSize = kWordBus ? 6 : 4;

  // The register file's order in the instruction encoding.
  enum Register { kAx, kCx, kDx, kBx, kSp, kBp, kSi, kDi };
  enum Segment : std::uint8_t { kEs, kCs, kSs, kDs };

  explicit I808x(Link& link) : link_(link) { power_on(); }

  std::array<std::uint16_t, 8> regs{};     // AX CX DX BX SP BP SI DI
  std::array<std::uint16_t, 4> segments{}; // ES CS SS DS

  // Power applied: the registers hold nothing in particular on a real part; here they are zero. Then a reset.
  void power_on();
  // RESET: the queue is emptied, CS=FFFF, IP, the flags and the other segments 0; the general registers are kept.
  void reset();

  // One instruction (see above).
  void step();

  // Start at cs:ip as after a jump, with `queue` already prefetched. For tests and snapshots.
  void start_at(std::uint16_t cs, std::uint16_t ip, std::span<const std::uint8_t> queue = {});

  void set_intr(bool level) { intr_line_ = level; }
  void set_nmi(bool level) { nmi_line_ = level; }
  void set_busy(bool level) { busy_line_ = level; }
  void set_hold(bool level) { hold_line_ = level; }
  [[nodiscard]] bool hlda() const { return hold_acknowledged_; }

  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }

  // The address of the instruction that the next step() runs.
  [[nodiscard]] std::uint16_t ip() const { return next_ip_; }
  void set_ip(std::uint16_t value) { start_at(segments[kCs], value); }
  [[nodiscard]] std::uint16_t flags() const { return eu_flags_pending_ ? eu_flags_ : flags_; }
  void set_flags(std::uint16_t value) {
    eu_flags_pending_ = false;
    flags_ = static_cast<std::uint16_t>((value & 0x0FD5) | 0xF002);
  }

  // The prefetch queue, oldest byte first; `index` below queue_length().
  [[nodiscard]] int queue_length() const { return queue_bytes_; }
  [[nodiscard]] std::uint8_t queue_byte(int index) const {
    return queue_[static_cast<std::size_t>((queue_head_ + index) % kQueueSize)];
  }

  void sync_state(emu::StateArchive& archive);

private:
  using BusCycle = x86::BusCycle;
  using TState = I8086Clock::TState;

  // A function, as Link is often the class that holds this one, which is only complete once the bodies are compiled.
  static constexpr bool traced() {
    return requires(Link& link, const I8086Clock& clock) { link.trace_clock(clock); };
  }

  // What the EU is waiting for the BIU to do.
  enum class Wait : std::uint8_t {
    kNone,
    kDelayTwo,      // two clocks before the request reaches the bus (a fetch was about to start, or is in T3)
    kDelayOne,
    kFirstStart,    // the first (or only) byte or word
    kFirstDone,
    kSecondDone,    // the second byte of a split word
    kCorrect,       // CORR: IP is taken back from the fetch pointer
    kSuspend,       // SUSP: the fetch under way finishes, and no more are made
  };

  // Which segment an EU transfer uses, as the microcode names them.
  enum class Space : std::uint8_t {
    kExtra,     // DA: ES, without override
    kNone,      // D0: no segment (ports, and the vector table at 0)
    kStack,     // DS: SS, without override
    kData,      // DD: the operand's segment: the override, else the addressing mode's, else DS
  };

  // What happens to IND after a transfer.
  enum class Adjust : std::uint8_t { kPlusTwo, kStringStep, kMinusTwo, kKeep };

  // The ALU's operations, with the encodings the opcode and ModR/M fields select them by.
  enum AluOperation : std::uint8_t {
    kAdd = 0x00, kOr, kAdc, kSbb, kAnd, kSub, kXor, kCmp,
    kRol = 0x08, kRor, kRcl, kRcr, kShl, kShr, kSetmo, kSar,
    kDaa = 0x14, kDas, kAaa, kAas,
    kInc = 0x18, kDec, kNot, kNeg,
  };

  // The loops that a step() leaves after one turn, for the next step() to come back to.
  enum class Repeat : std::uint8_t { kNo, kMove, kCompare, kStore, kWait };

  // ---- the clock (i8086_bus.inl) ----
  void next_clock() {
    end_clock();
    begin_clock();
  }
  void begin_clock();
  void end_clock();
  void run_bus_state();
  void settle_flags();
  [[nodiscard]] bool can_prefetch() const {
    return prefetching_ && !halt_blocks_prefetch_ && !transfer_pending_ && status_ == BusCycle::kPassive &&
           !after_t4_[0] && !queue_filled_;
  }
  [[nodiscard]] std::uint32_t bus_address(std::uint16_t offset) const {
    return space_ == Space::kNone ? offset
                                  : ((static_cast<std::uint32_t>(segments[bus_segment_]) << 4) + offset) & 0xFFFFF;
  }

  // ---- the EU's view of the bus ----
  void wait_step();
  void wait() {
    while (wait_ != Wait::kNone) {
      next_clock();
      wait_step();
    }
  }
  void start_transfer(BusCycle memory_kind, BusCycle port_kind, Space space, Adjust adjust);
  void read(Space space, Adjust adjust);
  void write(Space space, Adjust adjust);
  void acknowledge_interrupt();
  void transfer_done(std::uint16_t high_byte);
  void suspend();
  void correct();
  void flush();
  [[nodiscard]] std::uint8_t take_queue_byte(std::uint8_t queue_status);
  [[nodiscard]] std::uint8_t queue_read();
  void push_queue(std::uint8_t value) {
    queue_[static_cast<std::size_t>((queue_head_ + queue_bytes_) % kQueueSize)] = value;
    ++queue_bytes_;
    ++fetch_ip_;
  }

  // ---- the loader (i8086_execute.inl) ----
  [[nodiscard]] bool accept_interrupt();
  [[nodiscard]] bool load_opcode();
  void next_last();
  void next_last_unless_memory();
  void finish();
  void start_instruction();
  void run_unmicrocoded();
  void run_interrupt();
  void run_reset();
  void effective_address();
  void execute();

  // ---- operands ----
  [[nodiscard]] std::uint8_t reg8(int index) const {
    const std::uint16_t word = regs[static_cast<std::size_t>(index & 3)];
    return static_cast<std::uint8_t>((index & 4) != 0 ? word >> 8 : word);
  }
  void set_reg8(int index, std::uint8_t value) {
    std::uint16_t& word = regs[static_cast<std::size_t>(index & 3)];
    word = (index & 4) != 0 ? static_cast<std::uint16_t>((word & 0x00FF) | (value << 8))
                            : static_cast<std::uint16_t>((word & 0xFF00) | value);
  }
  [[nodiscard]] int modrm_reg() const { return (modrm_ >> 3) & 7; }
  [[nodiscard]] int modrm_rm() const { return modrm_ & 7; }
  [[nodiscard]] bool segment_operand() const { return opcode_ == 0x8C || opcode_ == 0x8E; }
  // A byte register is read with its other half above it, which some undefined instructions show.
  [[nodiscard]] std::uint16_t read_register(int index) const {
    if (word_) {
      return regs[static_cast<std::size_t>(index)];
    }
    const std::uint16_t word = regs[static_cast<std::size_t>(index & 3)];
    return (index & 4) != 0 ? static_cast<std::uint16_t>((word >> 8) | (word << 8)) : word;
  }
  void write_register(int index, std::uint16_t value) {
    if (word_) {
      regs[static_cast<std::size_t>(index)] = value;
    } else {
      set_reg8(index, static_cast<std::uint8_t>(value));
    }
  }
  [[nodiscard]] std::uint16_t read_rm() const { return memory_ ? operand_ : read_register(modrm_rm()); }
  [[nodiscard]] std::uint16_t read_reg() const {
    return segment_operand() ? segments[static_cast<std::size_t>(modrm_reg() & 3)] : read_register(modrm_reg());
  }
  void write_rm(std::uint16_t value);
  void write_reg(std::uint16_t value) {
    if (segment_operand()) {
      segments[static_cast<std::size_t>(modrm_reg() & 3)] = value;
    } else {
      write_register(modrm_reg(), value);
    }
  }
  [[nodiscard]] std::uint16_t accumulator() const {
    return word_ || kWordBus ? regs[kAx] : static_cast<std::uint16_t>(regs[kAx] & 0xFF);
  }
  void set_accumulator(std::uint16_t value) { write_register(kAx, value); }

  // ---- the ALU ----
  [[nodiscard]] std::uint32_t top_bit() const { return word_ ? 0x8000U : 0x80U; }
  [[nodiscard]] std::uint32_t operand_mask() const { return word_ ? 0xFFFFU : 0xFFU; }
  void load_alu_flags();
  void commit_alu_flags();
  void set_result_flags(std::uint32_t value);
  std::uint16_t alu_add(std::uint32_t a, std::uint32_t b, bool carry_in);
  std::uint16_t alu_subtract(std::uint32_t a, std::uint32_t b, bool borrow_in, bool keep_carry = false);
  std::uint16_t alu_increment(std::uint32_t a);
  std::uint16_t alu_decrement(std::uint32_t a);
  std::uint16_t alu_logic(std::uint32_t value);
  std::uint16_t alu_pass(std::uint32_t value);
  std::uint16_t alu_not(std::uint32_t value);
  std::uint16_t alu_rotate_left_carry(std::uint32_t value);
  std::uint16_t alu_rotate_right_carry(std::uint32_t value);
  [[nodiscard]] std::uint16_t shifted_right(std::uint32_t value, bool incoming) const;
  std::uint16_t alu(std::uint8_t operation, std::uint32_t a, std::uint32_t b);

  // ---- the microcode's routines (i8086_execute.inl) ----
  void take_jump() { next_clock(); }
  void execute_shift_group();
  void load_immediate();
  void store_rm(std::uint16_t value, bool compare = false);
  void write_operand();
  void arithmetic_rm_reg();
  void arithmetic_rm_immediate();
  void arithmetic_accumulator();
  void increment_operand(std::uint16_t source);
  void push_value(int source);
  void shift_by_cl();
  void near_call_tail(bool far_call);
  void far_call();
  void far_call_from_correct();
  void relative_jump();
  void far_return();
  void interrupt_from_vector(std::uint8_t vector);
  void interrupt_service();
  void divide_error();
  void multiply();
  void divide();
  void multiply_loop();
  [[nodiscard]] bool divide_loop();
  void negate_divisor();
  void negate_product();
  void negate_multiplier();
  void negate_dividend();
  [[nodiscard]] bool fix_quotient_sign(std::uint16_t& quotient);
  void multiply_flags(bool is_signed);
  void return_from_routine();
  [[nodiscard]] bool repeat_start();
  void repeat_interrupted();
  void string_move(bool resumed);
  void string_compare(bool resumed);
  void string_store(bool resumed);
  void wait_for_test();

  Link& link_;

  std::uint16_t flags_ = 0xF002;
  // F is loaded at the end of the clock that computes it, so for one clock the loader still sees the old flags.
  std::uint16_t eu_flags_ = 0;
  bool eu_flags_pending_ = false;
  std::uint8_t flag_opcode_ = 0; // CMC, CLC, STC, CLI, STI, CLD or STD, done by the decoder one clock later

  // The EU's internal registers.
  std::uint16_t tmpa_ = 0, tmpb_ = 0, tmpc_ = 0;
  std::uint16_t indirect_ = 0;  // IND: the address of the next transfer
  std::uint16_t operand_ = 0;   // OPR: its data
  std::uint8_t opcode_ = 0;
  std::uint8_t modrm_ = 0;
  bool word_ = true;            // word operands
  bool memory_ = false;         // the ModR/M operand is in memory
  bool port_ = false;           // transfers go to the I/O space
  bool rm_is_destination_ = true;
  Segment address_segment_ = kDs; // the addressing mode's default segment
  bool overridden_ = false;
  Segment override_ = kDs;
  bool repeat_ = false;         // F1: a REP prefix, or the sign of a product or quotient
  bool repeat_not_equal_ = false;
  Repeat repeat_loop_ = Repeat::kNo;

  // The ALU's flag outputs, before (or without) being loaded into F.
  bool alu_carry_ = false, alu_overflow_ = false, alu_sign_ = false, alu_zero_ = false, alu_auxiliary_ = false;
  std::uint8_t alu_parity_ = 0;
  bool alu_nonzero_ = false;    // all 16 bits of the last result, whatever the operand size (the loops' NZ)

  // The loader.
  std::uint8_t next_opcode_ = 0;
  std::uint16_t next_ip_ = 0;
  bool opcode_loaded_ = false;
  bool overlapped_ = false;     // the next opcode was taken a clock early (NX), so its first clock has begun
  bool after_prefix_ = false;
  bool interrupt_taken_ = false; // the last step entered a handler
  enum class Entry : std::uint8_t { kNone, kTrap, kNmi, kInterrupt, kReset } entry_ = Entry::kNone;
  bool boundary_checked_ = false; // this boundary's interrupts were already judged (the queue was empty then)
  bool boundary_enabled_ = false, boundary_inhibited_ = false;
  bool inhibit_next_ = false;   // after a load of a segment register no interrupt is taken for one instruction
  bool trap_pending_ = false;
  bool interrupts_enabled_ = false; // IF as the loader sees it this clock
  bool interrupt_waiting_ = false;  // something a repeated string instruction or WAIT stops for
  bool halted_ = false, halt_starting_ = false;

  // The BIU.
  TState t_state_ = TState::kIdle, next_t_state_ = TState::kIdle;
  BusCycle status_ = BusCycle::kPassive, last_status_ = BusCycle::kPassive;
  Wait wait_ = Wait::kNone;
  BusCycle transfer_kind_ = BusCycle::kPassive;
  Adjust adjust_ = Adjust::kKeep;
  Space transfer_space_ = Space::kData, space_ = Space::kNone;
  Segment bus_segment_ = kCs;
  std::uint8_t segment_status_ = 2; // S4:S3
  std::uint32_t address_ = 0;
  bool bus_word_ = false, fetched_word_ = false;
  std::uint16_t read_data_ = 0, write_data_ = 0, written_data_ = 0;
  std::uint32_t latched_address_ = 0; // the address latch's, from T1: the EU may set up the next transfer in T3
  bool latched_word_ = false;
  bool transfer_pending_ = false;  // the EU wants the bus: no fetch may start
  bool prefetching_ = true, flushing_ = false;
  bool fetch_done_ = false;
  std::array<bool, 3> after_t4_{};  // this clock was a T4, and the two before it
  bool ready_ = true;
  std::uint16_t fetch_segment_ = 0;
  std::uint16_t multiplexed_bus_ = 0; // AD15-AD0: a byte read on the 8086 latches the lane nothing drives as well
  bool halt_cycle_ = false, halt_blocks_prefetch_ = false;
  bool lock_starting_ = false, lock_ = false, acknowledge_lock_ = false;

  // The queue. fetch_ip_ is the BIU's IP, ahead of the program by the bytes in the queue.
  std::array<std::uint8_t, 8> queue_{};
  int queue_head_ = 0, queue_bytes_ = 0;
  bool queue_filled_ = false;
  std::uint16_t fetch_ip_ = 0;
  std::uint8_t queue_status_ = 0, queue_status_byte_ = 0;

  bool intr_line_ = false, nmi_line_ = false, nmi_latched_ = false, busy_line_ = false, hold_line_ = false;
  std::uint8_t nmi_clocks_ = 0;
  bool hold_acknowledged_ = false;
  std::uint64_t cycles_ = 0;
  I8086Clock clock_;
};

template <class Link>
using I8086 = I808x<Link, true>;
template <class Link>
using I8088 = I808x<Link, false>;

} // namespace vitrine::devices

#include "devices/cpu/i8086/i8086_bus.inl"
#include "devices/cpu/i8086/i8086_execute.inl"
