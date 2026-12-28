// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Juergen Buchmueller
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/upd7810/upd7810.cpp, upd7810_opcodes.cpp, upd7810_table.cpp (the uPD7801's part)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

namespace upd7801 {

// What an instruction does with its two operands, in the order of its bits 3 to 6. Those that test leave the first
// alone.
enum class Operation : std::uint8_t {
  kNone,
  kAnd,
  kXor,
  kOr,
  kAddSkipNoCarry,
  kSkipGreater,
  kSubSkipNoBorrow,
  kSkipLess,
  kAdd,
  kSkipBitsOn,
  kAddCarry,
  kSkipBitsOff,
  kSub,
  kSkipNotEqual,
  kSubBorrow,
  kSkipEqual,
};
constexpr bool only_tests(Operation operation) {
  return operation == Operation::kSkipGreater || operation == Operation::kSkipLess ||
         operation == Operation::kSkipBitsOn || operation == Operation::kSkipBitsOff ||
         operation == Operation::kSkipNotEqual || operation == Operation::kSkipEqual;
}
constexpr Operation operation_of(int code) { return static_cast<Operation>(code >> 3 & 0x0F); }

// An instruction's length in bytes and states. One that is skipped takes as long.
struct Timing {
  std::uint8_t length;
  std::uint8_t states;
};
constexpr std::array<Timing, 256> make_timings();
// An instruction of two opcode bytes.
constexpr Timing long_timing(int prefix, int code);
constexpr bool is_prefix(int opcode) {
  return opcode == 0x48 || opcode == 0x4C || opcode == 0x4D || opcode == 0x60 || opcode == 0x64 || opcode == 0x70 ||
         opcode == 0x74;
}

} // namespace upd7801

// NEC's uPD7801, an 8-bit microcomputer of 1980: registers in pairs with a second set, instructions that skip the next
// one instead of flags to branch on, three ports, a timer of 12 bits and a serial port. Its ROM and its RAM of 128
// bytes are the machine's to provide, in the one memory it addresses.
//
// Its time is counted in states, two of the crystal's periods each. The machine is a Link:
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   std::uint8_t read_port(Port port);                 // the pins; of port C only bits 0-2 and 7 are looked at
//   void write_port(Port port, std::uint8_t value);    // the latch
//   void serial_out(bool level);                       // SO
//
// With `Cmos` (alias Upd78c06 below) it is the uPD78C06 of a few years later: some fewer instructions, other times, and
// a timer of 8 bits that runs from the start and can turn a pin. Its state is four of the crystal's periods, and its
// Link has one more:
//
//   void timer_out(bool level);                        // TO
template <class Link, bool Cmos = false>
class Upd7801 {
public:
  enum Port : std::uint8_t { kPortA, kPortB, kPortC };

  // The program status word.
  static constexpr std::uint8_t kCarry = 0x01;
  static constexpr std::uint8_t kLoadedHl = 0x04; // L0: an MVI L or LXI H just now, so another does nothing
  static constexpr std::uint8_t kLoadedA = 0x08;  // L1: the same for MVI A
  static constexpr std::uint8_t kHalfCarry = 0x10;
  static constexpr std::uint8_t kSkip = 0x20;
  static constexpr std::uint8_t kZero = 0x40;

  // The interrupts, from the highest priority, as their request and mask bits.
  static constexpr std::uint8_t kInt0 = 0x01; // a level
  static constexpr std::uint8_t kIntT = 0x02; // the timer
  static constexpr std::uint8_t kInt1 = 0x04; // a rising edge
  static constexpr std::uint8_t kInt2 = 0x08; // an edge, whichever the mask register's bit 5 says
  static constexpr std::uint8_t kIntS = 0x10; // the serial port

  explicit Upd7801(Link& link) : link_(link) {}

  // The RESET pin.
  void reset();
  // One instruction, or one state of waiting. Returns its length in states.
  int execute();

  // The pins.
  void set_int0(bool level);
  void set_int1(bool level);
  void set_int2(bool level);
  void set_wait(bool level) { wait_ = level; }
  void set_serial_in(bool level) { serial_in_ = level; }
  void set_serial_clock(bool level);

  [[nodiscard]] std::uint8_t requests() const { return requests_; }
  // The last instruction ended with an interrupt: the next is its routine's first.
  [[nodiscard]] bool interrupted() const { return interrupted_; }

  void sync_state(emu::StateArchive& archive);

  // Indices into r and shadow.
  enum Register : std::uint8_t { V, A, B, C, D, E, H, L, kRegisters };
  std::array<std::uint8_t, kRegisters> r{};
  std::array<std::uint8_t, kRegisters> shadow{};
  std::uint16_t pc = 0;
  std::uint16_t sp = 0;
  std::uint8_t psw = 0;

private:
  using Operation = upd7801::Operation;

  std::uint8_t fetch() { return link_.read(pc++); }
  std::uint16_t fetch16();
  std::uint16_t fetch_working(); // an address in V's page
  void push(std::uint8_t value) { link_.write(--sp, value); }
  std::uint8_t pull() { return link_.read(sp++); }
  void push_pc();
  void pull_pc();
  void call(std::uint16_t address);

  [[nodiscard]] std::uint16_t pair(int high) const {
    return static_cast<std::uint16_t>(r[static_cast<std::size_t>(high)] << 8 | r[static_cast<std::size_t>(high) + 1]);
  }
  void set_pair(int high, int value);
  // The addressing modes by register pair, 1 to 7: BC, DE, HL, DE+, HL+, DE-, HL-.
  std::uint16_t pair_address(int mode);

  void set_flag(std::uint8_t flag, bool on) { psw = static_cast<std::uint8_t>(on ? psw | flag : psw & ~flag); }
  void skip_if(bool condition) { psw = static_cast<std::uint8_t>(condition ? psw | kSkip : psw); }
  std::uint8_t add(int left, int right, int carry);
  std::uint8_t subtract(int left, int right, int borrow);
  std::uint8_t operate(Operation operation, std::uint8_t left, std::uint8_t right);
  // INR and DCR: they skip on a carry, and leave the carry flag as it was.
  std::uint8_t step(std::uint8_t value, bool up);
  void decimal_adjust();

  [[nodiscard]] std::uint8_t read_special(int index);
  void write_special(int index, std::uint8_t value);

  void instruction(std::uint8_t opcode);
  void instruction_48(int code);
  void instruction_4d(int code);
  void instruction_60(int code);
  void instruction_64(int code);
  void instruction_70(int code);
  void instruction_74(int code);

  [[nodiscard]] int timer_period() const {
    if constexpr (Cmos) {
      constexpr std::uint8_t kSlow = 0x04;
      const int count = (timer_ & 0xFF) != 0 ? timer_ & 0xFF : 0x100;
      return kTimerStates * count * ((timer_mode_ & kSlow) != 0 ? 16 : 1);
    }
    return kTimerStates * (timer_ + 1);
  }
  [[nodiscard]] bool serial_enabled();
  void shift_serial_in();
  void run_serial(int states);
  void take_interrupt();

  static constexpr int kTimerStates = 8;
  static constexpr int kSerialStates = 4;              // of a bit by the chip's own clock
  static constexpr std::uint8_t kInt2Rising = 0x20;    // the mask register
  static constexpr std::uint8_t kSerialEnabled = 0x04; // port C's mode: its bit 2 is a port's, not the serial select
  static constexpr std::uint8_t kExternalClock = 0x80; // and its bit 7

  Link& link_;
  std::uint8_t requests_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t mode_b_ = 0;
  std::uint8_t mode_c_ = 0;
  std::uint8_t port_a_ = 0;
  std::uint8_t port_c_ = 0;
  bool interrupts_ = false;
  bool interrupted_ = false;      // for a debugger: not in the state
  bool interrupts_to_be_ = false; // EI takes effect after the next instruction
  bool halted_ = false;
  bool wait_ = false;
  bool int1_ = false;
  bool int2_ = false;
  std::uint16_t timer_ = 0;     // its reload value
  int timer_left_ = 0;          // the states until it runs out; 0 stopped
  std::uint8_t timer_mode_ = 0; // (Cmos)
  bool timer_out_ = false;      // (Cmos)
  std::uint8_t serial_ = 0;
  std::uint8_t serial_bits_ = 0;
  int serial_left_ = 0; // the states until the next bit by the chip's own clock; 0 stopped
  bool serial_in_ = false;
  bool serial_clock_ = false;
};

template <class Link>
using Upd78c06 = Upd7801<Link, true>;

} // namespace vitrine::devices

#include "devices/cpu/upd7801/upd7801.inl"
