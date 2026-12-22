// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (C) 2026 Daniel Balsom
// Derived from: XTCE-Blue src/core/generated_VX0/GeneratedCpu.h @ 8b6cb28 (github.com/dbalsom/XTCE-Blue): the bus
//   interface unit's rules, the decoder's and interrupts' timing, and the ALU's undefined flags
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   The execution unit written as C++ routines instead of a microcode interpreter (no microcode image), a step that
//   ends at the instruction boundary, HOLD/HLDA, savestates, the bus as a Link template.

#pragma once

#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/x86/x86_common.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's V30 (uPD70116) and V20 (uPD70108), clock by clock: pin-compatible with the 8086 and 8088, with the 80186's
// instructions, NEC's own (bit fields, packed decimal strings, REPC) and a mode that runs 8080 code. The PC-9801 and
// PC-88VA use the V30; many PC and XT owners put in a V20.
//
// They are not a faster 8086 but another design, with its own microcode: the bus and the execution unit overlap more,
// the effective address has its own adder, and shifts and multiplications take a clock a bit. As in the 8086's model
// (cpu/i8086), next_clock() ends one clock and starts the next, and the execution unit's routines (v30_execute.inl) call
// word() once for each step that NEC's microcode takes.
//
// step(), the Link and the lines in are the 8086's (see i8086.h), with one difference: a write reaches the Link in T3,
// not T4. In 8080 mode instruction_start() and ip() work the same; native_mode() tells the two apart.
template <class Link, bool kWordBus>
class NecV30 {
public:
  static constexpr int kQueueSize = kWordBus ? 6 : 4;

  enum Register { kAx, kCx, kDx, kBx, kSp, kBp, kSi, kDi };
  enum Segment : std::uint8_t { kEs, kCs, kSs, kDs };

  explicit NecV30(Link& link) : link_(link) { power_on(); }

  std::array<std::uint16_t, 8> regs{};     // AX CX DX BX SP BP SI DI (NEC: AW CW DW BW SP BP IX IY)
  std::array<std::uint16_t, 4> segments{}; // ES CS SS DS (NEC: DS1 PS SS DS0)

  void power_on();
  void reset();
  void step();
  void start_at(std::uint16_t cs, std::uint16_t ip, std::span<const std::uint8_t> queue = {});

  void set_intr(bool level) { intr_pin_ = level; }
  void set_nmi(bool level) {
    nmi_pending_ = nmi_pending_ || (level && !nmi_pin_);
    nmi_pin_ = level;
  }
  void set_busy(bool level) { busy_pin_ = level; } // POLL#
  void set_hold(bool level) { hold_pin_ = level; }
  [[nodiscard]] bool hlda() const { return hold_acknowledged_; }

  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  // False while it runs 8080 code (the MD flag is 0).
  [[nodiscard]] bool native_mode() const { return (flags_ & kModeFlag) != 0; }

  [[nodiscard]] std::uint16_t ip() const { return started_ ? instruction_ip_ : pc_; }
  void set_ip(std::uint16_t value) { start_at(segments[kCs], value); }
  [[nodiscard]] std::uint16_t flags() const { return flags_pending_ ? next_flags_ : flags_; }
  void set_flags(std::uint16_t value) {
    flags_pending_ = false;
    flags_ = static_cast<std::uint16_t>((value & (kAluFlags | kControlFlags)) | kFixedFlags | kModeFlag);
  }

  // The low byte alone, leaving the mode as it is.
  void set_flags_8080(std::uint8_t value) {
    flags_pending_ = false;
    flags_ = static_cast<std::uint16_t>((flags_ & 0xFF00) | (value & kAluFlags) | (kFixedFlags & 0xFF));
  }

  [[nodiscard]] int queue_length() const { return queue_bytes_; }
  [[nodiscard]] std::uint8_t queue_byte(int index) const {
    return queue_[static_cast<std::size_t>((queue_head_ + index) % kQueueSize)];
  }

  void sync_state(emu::StateArchive& archive);

private:
  using BusCycle = x86::BusCycle;
  using TState = I8086Clock::TState;

  static constexpr std::uint16_t kModeFlag = 0x8000; // MD: 1 in native mode
  static constexpr std::uint16_t kFixedFlags = 0x7002;
  static constexpr std::uint16_t kAluFlags =
      x86::kCarry | x86::kParity | x86::kAuxiliary | x86::kZero | x86::kSign | x86::kOverflow;
  static constexpr std::uint16_t kControlFlags = x86::kTrap | x86::kInterrupt | x86::kDirection;

  static constexpr bool traced() {
    return requires(Link& link, const I8086Clock& clock) { link.trace_clock(clock); };
  }

  enum class Alu : std::uint8_t {
    kAdd, kOr, kAdc, kSbb, kAnd, kSub, kXor, kCmp,
    kRol, kRor, kRcl, kRcr, kShl, kShr, kSar, kRol12,
    kDivide, kMultiply, kAdjustDecimal, kAdjustAscii, kBitMask,
    kInc, kDec, kNot, kNeg, kIncTwo, kDecTwo, kAbsolute, kPass,
  };
  enum class Temp : std::uint8_t { kA, kB, kC };
  enum class Space : std::uint8_t { kExtra, kPort, kStack, kData };

  // An operand of the instruction, as its opcode and ModR/M byte name it.
  struct Operand {
    enum class Kind : std::uint8_t { kWord, kByte, kSegment, kMemory } kind = Kind::kWord;
    std::uint8_t index = 0;
  };

  struct Transfer {
    std::uint32_t base = 0;
    std::uint16_t offset = 0;
    std::uint8_t bytes = 0;
    std::uint8_t segment = 0;
    bool write = false;
    bool port = false;
    bool acknowledge = false;
  };

  enum class Entry : std::uint8_t { kUndecided, kNone, kTrap, kNmi, kInterrupt, kReset };
  enum class FlushWait : std::uint8_t { kNone, kArbitration, kPostedIdle, kSuspend };

  // ---- the clock and the bus (v30_bus.inl) ----
  void next_clock() {
    if (clock_open_) {
      end_clock();
    }
    begin_clock();
  }
  void begin_clock();
  void end_clock();
  void run_bus();
  void run_halt_bus();
  void start_bus_cycle(bool fetch_ready, int request_delay);
  void complete_bus_cycle();
  void show_bus();
  void publish_prefetch();
  void push_queue(std::uint8_t value);
  [[nodiscard]] std::uint8_t take_queue_byte(bool first, bool delayed_status);
  [[nodiscard]] std::uint8_t microcode_queue_byte();
  [[nodiscard]] int microcode_queue_length() const {
    // The microcode gets the bytes a clock before the queue status shows them.
    return queue_bytes_ + (publish_delay_ == 1 ? pending_fetch_bytes_ : 0);
  }
  [[nodiscard]] static int transfer_width(std::uint32_t address, int bytes = 2) {
    return kWordBus && (address & 1) == 0 && bytes >= 2 ? 2 : 1;
  }
  [[nodiscard]] static int prefetch_limit(std::uint32_t address) { return kQueueSize - transfer_width(address); }
  [[nodiscard]] bool operand_reserves_bus() const {
    // The first transfer of an operand reserves the bus for the last two clocks of its address.
    return address_delay_ > 0 && address_delay_ <= 2 && (displacement_bytes_ != 1 || displacement_stalled_);
  }
  void request(Space space, bool write, int delay);
  void begin_request(const Transfer& transfer, int delay);
  void supply_write_data();
  void latch_operand();
  void suspend();
  [[nodiscard]] bool flush_ready(bool end, bool needs_operand);
  void flush(std::uint16_t target, bool from_operand, bool from_alu, bool end);
  void complete_flush(std::uint16_t target, bool from_operand, bool from_alu);
  void sample_flush_interrupt(bool end);

  // ---- interrupts and the instruction boundary (v30_bus.inl) ----
  [[nodiscard]] Entry select_interrupt(bool nmi, bool intr, bool trap) const;
  [[nodiscard]] Entry boundary_interrupt(bool trap) const;
  [[nodiscard]] bool boundary_has_interrupt() const {
    return boundary_ != Entry::kUndecided && boundary_ != Entry::kNone;
  }
  void latch_boundary(Entry entry);
  void sample_boundary(bool opcode_ready);
  [[nodiscard]] bool decode_trap() const;
  void begin_interrupt(Entry entry);
  [[nodiscard]] bool interrupt_waiting(bool trap) const {
    return !segment_shadow_ && (trap || nmi_sampled_ || (intr_ && (flags_ & x86::kInterrupt) != 0));
  }
  void enter_halt();
  void sample_halt_wake(bool nmi_at_decode);
  [[nodiscard]] bool halt_wake_ready();
  void retire();
  void clear_instruction_state();
  void finish();
  bool load_opcode();
  void load_next();

  // ---- the execution unit's steps (v30_execute.inl) ----
  void execution_clock();
  void word();
  void idle(int words) {
    for (int i = 0; i < words; ++i) {
      word();
    }
  }
  void end();
  void end_idle() {
    end();
    word();
    finish();
  }
  void jump() {
    branch_delay_ = true;
    sequential_ = false;
  }
  // To another routine. The choice of routine can overlap the wait for a write.
  void far_jump() {
    branch_delay_ = !write_waited_;
    sequential_ = false;
  }
  [[nodiscard]] std::uint8_t immediate_byte() {
    while (microcode_queue_length() < 1) {
      execution_clock();
    }
    return microcode_queue_byte();
  }
  void wait_slot() {
    while (request_queued_) {
      execution_clock();
    }
  }
  void sync_operand();
  [[nodiscard]] std::uint16_t take_operand() {
    sync_operand();
    operand_valid_ = false;
    return operand_;
  }
  void wait_flush(bool end, bool needs_operand) {
    while (!flush_ready(end, needs_operand)) {
      execution_clock();
      write_waited_ = false;
    }
  }
  void set_operand(std::uint16_t value);
  void set_index(std::uint16_t value) {
    index_ = value;
    index_clock_ = cycles_;
    index_pending_ = true;
  }
  void read(Space space) { request(space, false, 2); }
  void write(Space space);
  void commit_operand();
  [[nodiscard]] std::uint16_t program_counter() {
    pc_read_clock_ = cycles_;
    return pc_;
  }

  // ---- the ALU ----
  [[nodiscard]] std::uint16_t& temp(Temp which) {
    return which == Temp::kA ? tmpa_ : which == Temp::kB ? tmpb_ : tmpc_;
  }
  void set_alu(Alu operation, Temp source) {
    alu_ = operation;
    alu_source_ = source;
    alu_writes_flags_ = false;
  }
  void set_decoded_alu(Temp source);
  bool repeat_alu(Alu operation, Temp source, bool writes_flags = false);
  bool repeat_multiply();
  bool repeat_divide();
  void finish_divide();
  void prepare_divide(bool repeated);
  std::uint16_t result();
  void commit_flags() {
    flags_ = static_cast<std::uint16_t>((flags_ & ~alu_flag_mask_) | (alu_flags_ & alu_flag_mask_));
  }
  std::uint16_t adjustment();
  [[nodiscard]] bool alu_carry() const { return (alu_flags_ & x86::kCarry) != 0; }
  [[nodiscard]] bool alu_less() const {
    return ((alu_flags_ & x86::kSign) != 0) != ((alu_flags_ & x86::kOverflow) != 0);
  }
  void write_flags(std::uint16_t value) {
    next_flags_ = static_cast<std::uint16_t>((value & (kAluFlags | kControlFlags)) | kFixedFlags |
                                             (mode_writable_ ? value & kModeFlag : kModeFlag));
    flags_pending_ = true;
  }
  [[nodiscard]] std::uint16_t& forwarded_flags() { return flags_pending_ ? next_flags_ : flags_; }
  [[nodiscard]] std::uint16_t direction_step() const {
    const int step = word_ ? 2 : 1;
    return static_cast<std::uint16_t>((flags_ & x86::kDirection) != 0 ? -step : step);
  }
  [[nodiscard]] bool negative(std::uint16_t value) const { return (value & (word_ ? 0x8000 : 0x80)) != 0; }
  void capture_sign() { result_negative_ = absolute_negative_ != negative(tmpb_); }

  // ---- decoding and operands ----
  void run_instruction();
  bool run_prefix();
  void decode_operands();
  void decode_8080_operands();
  void load_modrm();
  void address_clocks();
  void prepare_address();
  [[nodiscard]] Operand register_operand(int index) const;
  [[nodiscard]] std::uint8_t reg8(int index) const {
    return static_cast<std::uint8_t>(regs[static_cast<std::size_t>(index & 3)] >> ((index & 4) != 0 ? 8 : 0));
  }
  void set_reg8(int index, std::uint16_t value);
  void set_segment(int index, std::uint16_t value, bool from_operand = false);
  std::uint16_t read_operand(Operand operand);
  void write_operand(Operand operand, std::uint16_t value);
  [[nodiscard]] bool short_immediate() const {
    return !word_ || (!extended_ && (opcode_ == 0x83 || opcode_ == 0x6A || opcode_ == 0x6B));
  }
  [[nodiscard]] static std::uint16_t extended(std::uint16_t value) {
    return static_cast<std::uint16_t>(static_cast<std::int8_t>(value));
  }
  [[nodiscard]] std::uint16_t swapped_ax() const {
    return static_cast<std::uint16_t>((regs[kAx] << 8) | (regs[kAx] >> 8));
  }
  [[nodiscard]] bool condition(int code) const;

  // ---- the instructions (v30_execute.inl) ----
  void run_entry();
  void execute(bool resumed);
  void immediate_to(Temp target, bool short_form);
  void immediate_word(Temp target);
  void branch_relative();
  void execute_unary_group();
  void execute_step_group();
  void shift_by_count();
  void interrupt_routine(bool enter_8080);
  void return_from_interrupt();
  void far_call();
  void far_return();
  void multiply_flags();
  void check_signed_product();
  void multiply_unsigned();
  void multiply_signed();
  void divide_unsigned();
  void divide_signed();
  void enter();
  void push_all();
  void pop_all();
  void bound();
  [[nodiscard]] bool repeat_again(bool waiting);
  [[nodiscard]] bool repeat_flags_match() const;
  void repeat_or_end();
  void repeat_end();
  void string_input(bool resumed);
  void string_output(bool resumed);
  void string_move(bool resumed);
  void string_compare(bool resumed);
  void string_store(bool resumed);
  void string_load(bool resumed);
  void string_scan(bool resumed);

  // ---- NEC's own (v30_extended.inl) ----
  void execute_extended();
  void bit_operation();
  void decimal_string();
  void rotate_digit(bool right);
  void insert_bits();
  void extract_bits();
  void extract_tail();

  // ---- 8080 mode (v30_8080.inl) ----
  void execute_8080();
  void execute_8080_extended();
  void address_8080();
  void pop_8080(Operand target);
  void return_8080();
  void call_8080(std::uint16_t target);
  [[nodiscard]] bool condition_8080() const;

  Link& link_;

  std::uint16_t pc_ = 0;
  std::uint16_t flags_ = 0xF002;
  std::uint16_t next_flags_ = 0;   // PSW is written a clock after the microcode gives it
  bool flags_pending_ = false;
  std::uint16_t decode_flags_ = 0; // PSW as the decoder sees it, a clock old
  bool mode_writable_ = false;     // between BRKEM and RETEM, POPF and RETI may change MD

  // The execution unit's registers.
  std::uint16_t tmpa_ = 0, tmpb_ = 0, tmpc_ = 0;
  std::uint16_t index_ = 0;        // the address of the next transfer
  std::uint16_t operand_ = 0;      // its data
  std::uint16_t count_ = 0;        // the loop counter
  bool operand_valid_ = false;
  bool index_pending_ = false;
  bool operand_latch_pending_ = false;
  std::uint64_t index_clock_ = 0, operand_clock_ = 0, cs_clock_ = 0;
  std::uint64_t pc_read_clock_ = 0;
  bool cs_from_operand_ = false;

  // The instruction.
  std::uint8_t opcode_ = 0, modrm_ = 0;
  bool extended_ = false;          // after 0Fh, or EDh in 8080 mode
  bool native_ = true;
  bool word_ = true;
  bool to_register_ = false;
  Operand first_, second_;         // the destination and the source, as the instruction names them
  Alu decoded_alu_ = Alu::kPass;
  std::uint8_t repeat_prefix_ = 0;
  std::uint8_t segment_override_ = 0xFF;
  std::uint8_t default_segment_ = kDs;
  std::uint8_t prefix_count_ = 0;
  bool locked_ = false;
  std::uint16_t address_ = 0;
  std::uint8_t displacement_bytes_ = 0;
  std::uint16_t displacement_ = 0;
  bool displacement_stalled_ = false;
  std::uint8_t address_delay_ = 0;
  bool operand_write_prepared_ = false;
  bool vector_access_ = false;
  bool segment_shadow_ = false;    // no interrupt before the next instruction

  // The sequencer.
  bool word_ready_ = false;        // the first step runs in the clock that has already begun
  bool branch_delay_ = false;
  bool repeat_delay_ = false;
  bool sequential_ = true;
  bool write_waited_ = false, write_lookahead_ = false;
  bool end_requested_ = false, busy_at_end_ = false;
  bool resume_ = false;            // a repeated instruction that goes on in the next step()

  // The ALU.
  Alu alu_ = Alu::kAdd;
  Temp alu_source_ = Temp::kA;
  bool alu_writes_flags_ = false;
  bool alu_zero_ = false;
  std::uint16_t alu_flags_ = 0, alu_flag_mask_ = 0;
  std::uint16_t previous_b_ = 0;
  Alu adjust_ = Alu::kPass;
  bool adjust_carry_ = false, adjust_auxiliary_ = false;
  bool divide_negative_ = false;
  std::int32_t divide_high_ = 0;
  bool absolute_negative_ = false, result_negative_ = false;

  // The boundary.
  bool started_ = false;           // the next instruction's first byte has left the queue, or an interrupt was taken
  Entry entry_ = Entry::kNone;
  bool interrupt_taken_ = false;
  std::uint16_t instruction_ip_ = 0;
  Entry boundary_ = Entry::kUndecided;
  bool boundary_trap_ = false;
  bool boundary_interrupts_ = true;
  std::uint64_t boundary_clock_ = 0;
  bool instruction_trap_ = false, trap_pending_ = false;
  bool prefix_clock_ = false;      // the clock after a prefix's first byte
  bool halted_ = false;
  bool halt_bus_waiting_ = false;
  std::uint64_t halt_bus_clock_ = 0;
  bool halt_waking_ = false;
  std::uint64_t halt_wake_clock_ = 0;
  TState halt_state_ = TState::kIdle;
  std::uint8_t halt_fetch_clocks_ = 0, halt_refill_delay_ = 0;

  // The bus interface unit.
  TState t_state_ = TState::kIdle;
  bool bus_fetch_ = false, bus_write_ = false, bus_port_ = false, bus_acknowledge_ = false;
  std::uint8_t bus_bytes_ = 0, bus_segment_ = 0;
  std::uint32_t bus_address_ = 0;
  std::uint16_t bus_value_ = 0;
  std::uint8_t idle_clocks_ = 0;
  Transfer active_, queued_;
  bool request_pending_ = false, request_queued_ = false, write_accepted_ = false;
  int request_delay_ = 0, reserve_delay_ = 0, queued_delay_ = 0;
  std::uint8_t bytes_done_ = 0;
  std::uint16_t read_data_ = 0, write_data_ = 0, queued_data_ = 0;
  bool write_data_ready_ = false, queued_data_ready_ = false, queued_forward_ = false;
  bool supplying_data_ = false;    // a write waits for the microcode's data
  std::array<std::uint16_t, 4> reads_{}; // finished reads that the microcode hasn't taken
  int read_head_ = 0, read_count_ = 0;

  // The queue. fetch_pc_ is ahead of pc_ by the bytes in it.
  std::array<std::uint8_t, 8> queue_{};
  int queue_head_ = 0, queue_bytes_ = 0;
  std::uint16_t fetch_pc_ = 0;
  std::uint16_t pending_fetch_ = 0;
  std::uint8_t pending_fetch_bytes_ = 0, publish_delay_ = 0;
  int fetch_delay_ = 0;
  bool fetch_current_ = false;     // the fetch on the bus is for the present queue, not for one flushed since
  bool prefetch_suspended_ = false;
  std::uint8_t suspend_delay_ = 0;
  FlushWait flush_wait_ = FlushWait::kNone;
  bool flush_overlaps_interrupt_ = false, suspend_after_flush_ = false;
  bool flush_from_operand_ = false, flush_from_alu_ = false;
  std::uint8_t flush_delay_ = 0;
  std::uint16_t flush_target_ = 0;
  std::uint8_t queue_status_ = 0, queue_status_byte_ = 0;
  std::uint8_t next_queue_status_ = 0, next_queue_status_byte_ = 0;

  bool intr_pin_ = false, nmi_pin_ = false, busy_pin_ = false, hold_pin_ = false;
  bool intr_ = false, intr_sampled_ = false;
  bool nmi_pending_ = false, nmi_sampled_ = false, nmi_at_retirement_ = false;
  bool prefix_lock_ = false, interrupt_lock_ = false, lock_ = false;
  bool hold_acknowledged_ = false;
  bool clock_open_ = false;
  std::uint64_t cycles_ = 0;
  I8086Clock clock_;
};

template <class Link>
using V30 = NecV30<Link, true>;
template <class Link>
using V20 = NecV30<Link, false>;

} // namespace vitrine::devices

#include "devices/cpu/v30/v30_bus.inl"
#include "devices/cpu/v30/v30_execute.inl"
#include "devices/cpu/v30/v30_extended.inl"
#include "devices/cpu/v30/v30_8080.inl"
