// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller
// Derived from: MAME @ db241df3f0 src/devices/cpu/upd7810/upd7810.cpp, upd7810_opcodes.cpp, upd7810_table.cpp (the
// uPD78C11's part)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/upd7801/upd7801.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

namespace upd7810 {

// An instruction's length in bytes, and its states when it is done and when it is skipped.
struct Timing {
  std::uint8_t length;
  std::uint8_t states;
  std::uint8_t skipped;
};
constexpr Timing timing_of(int opcode);
// An instruction of two opcode bytes.
constexpr Timing long_timing(int prefix, int code);

} // namespace upd7810

// NEC's uPD78C11, one of the "87AD" microcomputers: the uPD7801's instructions with other codes, a sixteen bit
// accumulator EA, multiplication and division, five ports, two timers of 8 bits and an event counter of 16. Its 4K of
// ROM and 256 bytes of RAM are the machine's to provide, in the one memory it addresses.
//
// Its time is counted in states, three of the crystal's periods each. The machine is a Link:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t read_port(Port port);                 // the pins
//   void write_port(Port port, std::uint8_t value);    // what the pins are driven to, those that are inputs high
//
// The outputs of the timers are pins of port C. While they turn, `offset()` says when in the instruction.
template <class Link>
class Upd7810 {
public:
  enum Port : std::uint8_t { kPortA, kPortB, kPortC, kPortD, kPortF, kPorts };

  // The program status word.
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kLoadedHl = 0x04; // L0: an MVI L or LXI H just now, so another does nothing
  static constexpr std::uint8_t kLoadedA = 0x08;  // L1: the same for MVI A
  static constexpr std::uint8_t kHalfCarry = 0x10;
  static constexpr std::uint8_t kSkip = 0x20;
  static constexpr std::uint8_t kZero = 0x40;

  explicit Upd7810(Link& link) : link_(link) {}

  // The RESET pin.
  void reset();
  // One instruction, or one state of waiting. Returns its length in states.
  int execute();

  // The pins of the interrupts: /NMI and INT2 ask as they fall, INT1 as it rises.
  void set_nmi(bool level);
  void set_int1(bool level);
  void set_int2(bool level);

  [[nodiscard]] int offset() const { return offset_; }
  // The RAM inside can be switched off, for memory outside in its place.
  [[nodiscard]] bool has_inner_ram() const { return (memory_mode_ & 0x08) != 0; }
  // The last instruction ended with an interrupt: the next is its routine's first.
  [[nodiscard]] bool interrupted() const { return interrupted_; }

  void sync_state(emu::StateArchive& archive);

  // Indices into r and shadow.
  enum Register : std::uint8_t { V, A, B, C, D, E, H, L, kRegisters };
  std::array<std::uint8_t, kRegisters> r{};
  std::array<std::uint8_t, kRegisters> shadow{};
  std::uint16_t ea = 0;
  std::uint16_t shadow_ea = 0;
  std::uint16_t pc = 0;
  std::uint16_t sp = 0;
  std::uint8_t psw = 0;

private:
  using Operation = upd7801::Operation;

  // The interrupts and other events, as SKIT numbers them. The mask registers have the first in the same places.
  enum Event : std::uint8_t {
    kNmi,
    kTimer0,
    kTimer1,
    kInt1,
    kInt2,
    kEvent0,
    kEvent1,
    kCounterIn,
    kConverter,
    kReceived,
    kSent,
    kSerialFault,
    kOverflow
  };
  static constexpr std::uint32_t bit(Event event) { return std::uint32_t{1} << event; }

  // The registers of the instructions 4C, 4D and 64.
  enum Special : std::uint8_t {
    kPa,
    kPb,
    kPc,
    kPd,
    kPf = 0x05,
    kMkh,
    kMkl,
    kAnm,
    kSmh,
    kSml,
    kEom,
    kEtmm,
    kTmm,
    kMm = 0x10,
    kMcc,
    kMa,
    kMb,
    kMc,
    kMf = 0x17,
    kTxb,
    kRxb,
    kTm0,
    kTm1,
    kZcm = 0x28
  };

  std::uint8_t fetch() { return link_.read(pc++); }
  std::uint16_t fetch16();
  std::uint16_t fetch_working(); // an address in V's page
  void push(std::uint8_t value) { link_.write(--sp, value); }
  std::uint8_t pull() { return link_.read(sp++); }
  void push_pc();
  void pull_pc();
  void call(std::uint16_t address);
  [[nodiscard]] std::uint16_t read16(std::uint16_t address);
  void write16(std::uint16_t address, std::uint16_t value);

  [[nodiscard]] std::uint16_t pair(int high) const {
    return static_cast<std::uint16_t>(r[static_cast<std::size_t>(high)] << 8 | r[static_cast<std::size_t>(high) + 1]);
  }
  void set_pair(int high, int value);
  // The addressing modes by register pair, 1 to 7: BC, DE, HL, DE+, HL+, DE-, HL-, stepping by `size`.
  std::uint16_t pair_address(int mode, int size = 1);
  // And 3 to 7: DE and a byte, HL and A, B, EA or a byte.
  std::uint16_t indexed_address(int mode);

  void set_flag(std::uint8_t flag, bool on) { psw = static_cast<std::uint8_t>(on ? psw | flag : psw & ~flag); }
  void skip_if(bool condition) { psw = static_cast<std::uint8_t>(condition ? psw | kSkip : psw); }
  int add(int left, int right, int carry, int most = 0xFF);
  int subtract(int left, int right, int borrow, int most = 0xFF);
  int operate(Operation operation, int left, int right, int most = 0xFF);
  // INR and DCR: they skip on a carry, and leave the carry flag as it was.
  std::uint8_t step(std::uint8_t value, bool up);
  void decimal_adjust();
  void shift(int code);
  void multiply_or_divide(int code);
  void skip_by_event(int code);

  [[nodiscard]] std::uint8_t read_special(int index);
  void write_special(int index, std::uint8_t value);
  [[nodiscard]] std::uint8_t mode(Port port) const { return modes_[port]; }
  void set_mode(Port port, std::uint8_t value);
  std::uint8_t read_pins(Port port);
  void drive(Port port);
  void write_output_mode(std::uint8_t value);
  void write_counter_output(std::size_t output);

  void instruction(std::uint8_t opcode);
  void instruction_48(int code);
  void instruction_60(int code);
  void instruction_64(int code);
  void instruction_70(int code);
  void instruction_74(int code);

  void run_timers(int states);
  void run_timer(std::size_t timer, int states, int divider);
  void count_timer(std::size_t timer);
  void turn_output();
  void count_event();
  void take_interrupt();

  static constexpr int kCountStates = 4;       // twelve of the crystal's periods
  static constexpr int kSlowCountStates = 128; // 384

  Link& link_;
  std::uint32_t events_ = 0;
  std::uint16_t mask_ = 0; // MKH and MKL
  std::array<std::uint8_t, kPorts> latches_{};
  std::array<std::uint8_t, kPorts> modes_{}; // ones for inputs; port D has none
  std::uint8_t control_mode_ = 0;            // MCC: which pins of port C are the timers' and others'
  std::uint8_t memory_mode_ = 0x08;
  std::uint8_t converter_mode_ = 0;
  std::uint8_t serial_mode_ = 0;
  bool interrupts_ = false;
  bool interrupts_to_be_ = false; // EI takes effect after the next instruction
  bool interrupted_ = false;      // for a debugger: not in the state
  bool halted_ = false;
  bool stopped_ = false;
  bool nmi_ = true;
  bool int1_ = false;
  bool int2_ = true;

  std::uint8_t timer_mode_ = 0;
  std::array<std::uint8_t, 2> compare_{};
  std::array<std::uint8_t, 2> count_{};
  std::array<int, 2> prescale_{};
  bool output_ = false; // TO

  std::uint8_t event_mode_ = 0;  // ETMM
  std::uint8_t output_mode_ = 0; // EOM
  std::array<std::uint16_t, 2> event_compare_{};
  std::uint16_t event_count_ = 0;
  int event_prescale_ = 0;
  std::array<bool, 2> next_level_{};     // LV0, LV1
  std::array<bool, 2> counter_output_{}; // CO0, CO1
  int offset_ = 0;                       // only within execute()
};

} // namespace vitrine::devices

#include "devices/cpu/upd7810/upd7810.inl"
