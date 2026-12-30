// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL @ 0c3e44a468
//               emulator/emubase/Processor.cpp and Processor.h (the HALT mode, its instructions, the copies of
// PC and PSW, and the order of the interrupts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/k1801vm1/pdp11_disassembler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// What a bus cycle is for, when the processor asks how long the device needs.
enum class K1801Vm2Cycle : std::uint8_t { Read, Write };

enum K1801Vm2Request : std::uint8_t {
  kVm2PowerFail = 0x01, // ACLO going down: vector 24
  kVm2Halt = 0x02,      // the HALT line: a trap into the HALT mode, not maskable from the USER mode
  kVm2Event = 0x04,     // EVNT: vector 100
  kVm2Vectored = 0x08,  // VIRQ: the device gives its vector
};

// What an 1801VM2 asks of the machine around it. `halt` says that the access is to the HALT mode's address space.
//
//   static constexpr std::uint16_t kSelect;   // the "non-addressable register": its high byte is where the HALT mode's
//                                             // vectors begin; bit 7 set says that there is no program for the FIS
//                                             codes
//   std::uint16_t select_register();          // optional: what RSEL reads, if switches set its low bits
//   bool read_word(std::uint16_t address, bool halt, std::uint16_t& value);      // the address is even
//   bool write_word(std::uint16_t address, bool halt, std::uint16_t value);
//   bool write_byte(std::uint16_t address, bool halt, std::uint8_t value);
//     False: no device replied, and the processor takes a bus error.
//   int bus_time(std::uint16_t address, bool halt, K1801Vm2Cycle cycle);
//     The least time from this cycle to the next, in half clocks; 0 for memory as fast as that of the UKNC's central
//     processor, which the times below were measured with.
//   std::uint8_t interrupt_requests();                          // K1801Vm2Request bits
//   std::uint16_t take_interrupt(K1801Vm2Request request);      // the vector of a vectored one
//   void bus_reset();                                           // the INIT line
//   void instruction(std::uint16_t pc);                         // before each, for debugging

// The 1801VM2 (К1801ВМ2), the PDP-11 on one chip that followed the 1801VM1: it adds the EIS instructions (MUL, DIV,
// ASH, ASHC) and a second mode, HALT, with an address space, vectors and instructions of its own. The UKNC has two.
//
// Times are in halves of the processor's clock. An instruction runs at once and then takes as long as real ones were
// measured to: the tables come from photographs of test programs on UKNCs (github.com/nzeemin/ukncbtl-testbench,
// folder realhardware). Memory slower than the central processor's holds an instruction up by its bus cycles.
template <class Link>
class K1801Vm2 {
public:
  enum Flag : std::uint16_t {
    kCarry = 0x0001,
    kOverflow = 0x0002,
    kZero = 0x0004,
    kNegative = 0x0008,
    kTrace = 0x0010,
    kPriority = 0x0080, // masks EVNT and VIRQ
    kHaltMode = 0x0100,
  };
  static constexpr int kStackPointer = 6;
  static constexpr int kProgramCounter = 7;
  static constexpr Pdp11Codes kCodes = Pdp11Codes::Vm2; // for a debugger

  explicit K1801Vm2(Link& link) : link_(link) {}

  void power_on() {
    registers_.fill(0);
    psw_copy_ = kStartStatus;
    pc_copy_ = 0xFFFF;
    restart();
  }
  // DCLO and then ACLO released: the first instruction is where vector 0 of the HALT mode points.
  void restart() {
    psw_ = kStartStatus;
    waiting_ = false;
    single_step_ = false;
    bus_error_ = false;
    trap_ = Trap::Start;
    time_ += time_ & 1;
  }

  // One instruction, or one step of waiting, or the entry to one interrupt.
  void step() {
    bus_busy_ = 0;
    if (single_step_) {
      single_step_ = false; // STEP and RTT let one instruction run before anything interrupts
    } else if (choose_interrupt()) {
      return;
    }
    if (waiting_) {
      time_ += kWaitStep;
      return;
    }
    link_.instruction(registers_[kProgramCounter]);
    length_ = kShortest;
    std::uint16_t code = 0;
    if (!fetch(code)) {
      trap_ = Trap::BusError;
    } else {
      bus_error_ = false;
      if (!execute(code)) {
        trap_ = Trap::BusError;
      }
    }
    time_ += std::max(length_, bus_busy_);
  }

  [[nodiscard]] std::int64_t time() const { return time_; }
  [[nodiscard]] std::uint16_t register_value(int number) const { return registers_[static_cast<std::size_t>(number)]; }
  [[nodiscard]] std::uint16_t instruction_address() const { return registers_[kProgramCounter]; }
  [[nodiscard]] std::uint16_t psw() const { return psw_; }
  [[nodiscard]] bool halt_mode() const { return (psw_ & kHaltMode) != 0; }
  [[nodiscard]] bool waiting() const { return waiting_; }

  // For a debugger and for a machine that loads a program.
  void set_register(int number, std::uint16_t value) {
    registers_[static_cast<std::size_t>(number)] = value;
    if (number == kProgramCounter) {
      copy_pc();
    }
  }
  void set_psw(std::uint16_t value) {
    psw_ = static_cast<std::uint16_t>(value & kStatusBits);
    copy_psw();
  }
  void continue_at(std::uint16_t address, std::uint16_t /*word*/) {
    set_register(kProgramCounter, address);
    waiting_ = false;
    trap_ = Trap::None;
  }
  // Let time pass, for a machine that holds the processor or does the work of a loop itself.
  void skip(std::int64_t half_clocks) { time_ += half_clocks; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("k1801vm2", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("psw", psw_);
      archive.sync("pc_copy", pc_copy_);
      archive.sync("psw_copy", psw_copy_);
      archive.sync("time", time_);
      archive.sync("trap", trap_);
      archive.sync("waiting", waiting_);
      archive.sync("single_step", single_step_);
      archive.sync("bus_error", bus_error_);
    });
  }

private:
  enum class Trap : std::uint8_t {
    None,
    Start,
    Halt,
    Breakpoint,
    InputOutput,
    Emulator,   // EMT
    Programmed, // TRAP
    FloatingPoint,
    BusError,
    IllegalMode, // JMP or JSR to a register
    Reserved,
  };

  // Where an operand is.
  struct Operand {
    bool in_register = false;
    int number = 0;
    std::uint16_t address = 0;
  };

  static constexpr std::uint16_t kStatusBits = 0x01FF;
  static constexpr std::uint16_t kStartStatus = 0x01FF;
  static constexpr std::uint16_t kConsoleStatus = kHaltMode | kPriority; // the copies of PC and PSW stand still
  static constexpr std::uint16_t kArithmeticFlags = kNegative | kZero | kOverflow | kCarry;
  static constexpr std::uint16_t kUserSpaceEnd = 0160000;

  static constexpr std::uint16_t kBusErrorVector = 0004;
  static constexpr std::uint16_t kReservedVector = 0010;
  static constexpr std::uint16_t kTraceVector = 0014;
  static constexpr std::uint16_t kInputOutputVector = 0020;
  static constexpr std::uint16_t kPowerFailVector = 0024;
  static constexpr std::uint16_t kEmulatorVector = 0030;
  static constexpr std::uint16_t kTrapVector = 0034;
  static constexpr std::uint16_t kEventVector = 0100;
  static constexpr std::uint16_t kHaltVector = 0170;
  static constexpr std::uint16_t kDoubleErrorVector = 0174;

  // ---- times, in half clocks ----
  using ByMode = std::array<std::int16_t, 8>;
  using ByModes = std::array<ByMode, 8>; // the source's mode, then the destination's

  // Measured on a UKNC's central processor (ukncbtl-testbench, realhardware: MOV01, BIS and ADD01, CMP01, OP1_1).
  static constexpr ByModes kMoveTime = {{
      {25, 70, 70, 96, 70, 96, 96, 128},
      {66, 100, 100, 132, 100, 140, 132, 164},
      {66, 100, 100, 132, 100, 140, 132, 164},
      {94, 140, 140, 160, 140, 166, 164, 192},
      {66, 100, 100, 132, 100, 140, 132, 164},
      {94, 140, 140, 160, 140, 166, 164, 192},
      {94, 132, 132, 164, 132, 164, 160, 192},
      {120, 160, 160, 192, 160, 192, 192, 220},
  }};
  static constexpr ByModes kModifyTime = {{
      {25, 80, 80, 118, 80, 118, 118, 143},
      {66, 118, 118, 152, 129, 160, 152, 186},
      {66, 118, 118, 152, 129, 160, 152, 186},
      {94, 142, 142, 170, 160, 188, 186, 213},
      {66, 118, 118, 152, 129, 160, 152, 186},
      {94, 142, 142, 170, 160, 188, 186, 213},
      {94, 160, 160, 186, 160, 186, 170, 212},
      {120, 178, 178, 212, 178, 212, 212, 240},
  }};
  static constexpr ByModes kCompareTime = {{
      {25, 66, 66, 94, 66, 94, 94, 120},
      {66, 94, 94, 132, 100, 132, 132, 164},
      {66, 94, 94, 132, 100, 132, 132, 164},
      {94, 120, 120, 160, 132, 164, 164, 192},
      {66, 94, 94, 132, 100, 132, 132, 164},
      {94, 120, 120, 160, 132, 164, 164, 192},
      {94, 132, 132, 160, 132, 160, 160, 188},
      {120, 160, 160, 188, 160, 188, 188, 216},
  }};
  static constexpr ByMode kSetStatusTime = {32, 80, 80, 108, 80, 108, 108, 140}; // MTPS

  // Measured too (OP1_1, TSSPD, and the photographs named for the instruction).
  static constexpr int kShortest = 25;
  static constexpr int kFlagTime = 28; // NOP and the condition codes
  static constexpr int kBranchTime = 50;
  static constexpr int kNoBranchTime = 26;
  static constexpr int kLoopTime = 60; // SOB
  static constexpr int kLastLoopTime = 34;
  static constexpr int kMultiplyTime = 192;
  static constexpr int kDivideTime = 256;
  static constexpr int kShiftTime = 48;       // ASH, and 8 a place; to the right the first is free
  static constexpr int kDoubleShiftTime = 64; // ASHC
  static constexpr int kShiftPlaceTime = 8;
  static constexpr int kExtendedMemoryTime = 8;  // that MUL, DIV, ASH and ASHC add to the operand's
  static constexpr int kByteImmediateTime = 28;  // a byte taken from the instruction stream is fetched twice
  static constexpr int kIndexedJumpBusTime = 16; // JMP x(R) beyond its two words, on the peripheral processor

  // JMP (R) and x(R) were measured. The rest is UKNCBTL's table less what it is over for those.
  static constexpr ByMode kJumpTime = {0, 70, 70, 96, 70, 96, 80, 108};
  static constexpr int kCallTime = 48; // that JSR adds to JMP
  static constexpr int kReturnTime = 78;
  static constexpr int kInterruptReturnTime = 158;
  static constexpr int kMarkTime = 110;
  static constexpr int kTrapTime = 292;
  static constexpr int kResetTime = 2 * (105 + 968); // the technical description of the 1801VM2, page 134
  static constexpr int kNoReplyTime = 128;
  static constexpr int kWaitStep = 24;

  // ---- the bus ----
  bool read(std::uint16_t address, bool halt, std::uint16_t& value) {
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    bus_busy_ += link_.bus_time(even, halt, K1801Vm2Cycle::Read);
    return replied(link_.read_word(even, halt, value));
  }
  bool write(std::uint16_t address, bool halt, std::uint16_t value) {
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    bus_busy_ += link_.bus_time(even, halt, K1801Vm2Cycle::Write);
    return replied(link_.write_word(even, halt, value));
  }
  bool replied(bool reply) {
    if (!reply) {
      bus_busy_ += kNoReplyTime;
    }
    return reply;
  }
  bool read(std::uint16_t address, std::uint16_t& value) { return read(address, halt_mode(), value); }
  bool write(std::uint16_t address, std::uint16_t value) { return write(address, halt_mode(), value); }
  bool fetch(std::uint16_t& word) {
    const std::uint16_t address = registers_[kProgramCounter];
    set_register(kProgramCounter, static_cast<std::uint16_t>(address + 2));
    return read(address, word);
  }
  bool push(std::uint16_t value) {
    registers_[kStackPointer] = static_cast<std::uint16_t>(registers_[kStackPointer] - 2);
    return write(registers_[kStackPointer], value);
  }
  bool pop(std::uint16_t& value) {
    const std::uint16_t address = registers_[kStackPointer];
    registers_[kStackPointer] = static_cast<std::uint16_t>(address + 2);
    return read(address, value);
  }
  // The word fetched ahead is no use after a jump.
  void refill() { bus_busy_ += link_.bus_time(registers_[kProgramCounter], halt_mode(), K1801Vm2Cycle::Read); }

  // ---- operands ----
  bool locate(int specifier, bool byte, Operand& operand) {
    const int number = specifier & 7;
    auto& pointer = registers_[static_cast<std::size_t>(number)];
    const int step = byte && number < kStackPointer ? 1 : 2;
    operand = {};
    operand.number = number;
    switch ((specifier >> 3) & 7) {
    case 0:
      operand.in_register = true;
      return true;
    case 1:
      operand.address = pointer;
      return true;
    case 2:
      operand.address = pointer;
      set_register(number, static_cast<std::uint16_t>(pointer + step));
      return true;
    case 3: {
      const std::uint16_t address = pointer;
      set_register(number, static_cast<std::uint16_t>(address + 2));
      return read(address, operand.address);
    }
    case 4:
      set_register(number, static_cast<std::uint16_t>(pointer - step));
      operand.address = pointer;
      return true;
    case 5:
      set_register(number, static_cast<std::uint16_t>(pointer - 2));
      return read(pointer, operand.address);
    default: {
      std::uint16_t index = 0;
      if (!fetch(index)) {
        return false;
      }
      operand.address = static_cast<std::uint16_t>(pointer + index); // PC has moved on
      return ((specifier >> 3) & 7) == 6 || read(operand.address, operand.address);
    }
    }
  }
  bool load(const Operand& operand, bool byte, std::uint16_t& value) {
    if (operand.in_register) {
      value = registers_[static_cast<std::size_t>(operand.number)];
    } else if (!read(operand.address, value)) {
      return false;
    } else if (byte && (operand.address & 1) != 0) {
      value = static_cast<std::uint16_t>(value >> 8);
    }
    if (byte) {
      value = static_cast<std::uint16_t>(value & 0xFF);
    }
    return true;
  }
  // A byte leaves the high half of a register as it was.
  bool store(const Operand& operand, bool byte, std::uint16_t value) {
    if (operand.in_register) {
      const std::uint16_t old = registers_[static_cast<std::size_t>(operand.number)];
      set_register(operand.number, byte ? static_cast<std::uint16_t>((old & 0xFF00) | (value & 0xFF)) : value);
      return true;
    }
    if (!byte) {
      return write(operand.address, value);
    }
    bus_busy_ += link_.bus_time(operand.address, halt_mode(), K1801Vm2Cycle::Write);
    return replied(link_.write_byte(operand.address, halt_mode(), static_cast<std::uint8_t>(value & 0xFF)));
  }
  bool load_source(int code, bool byte, std::uint16_t& value) {
    Operand source;
    const int specifier = (code >> 6) & 077;
    if (!locate(specifier, byte, source) || !load(source, byte, value)) {
      return false;
    }
    if (byte && specifier == kImmediate) {
      refill();
      extra_ = kByteImmediateTime;
    }
    return true;
  }

  // ---- the status word ----
  void copy_pc() {
    if ((psw_ & kConsoleStatus) != kConsoleStatus) {
      pc_copy_ = registers_[kProgramCounter];
    }
  }
  void copy_psw() {
    if ((psw_ & kConsoleStatus) != kConsoleStatus) {
      psw_copy_ = psw_;
    }
  }
  void set_low_status(int value) {
    psw_ = static_cast<std::uint16_t>((psw_ & kHaltMode) | (value & 0xFF));
    copy_psw();
  }
  void set_flags(bool negative, bool zero, bool overflow, bool carry) {
    set_low_status((psw_ & ~kArithmeticFlags) | (negative ? kNegative : 0) | (zero ? kZero : 0) |
                   (overflow ? kOverflow : 0) | (carry ? kCarry : 0));
  }
  void set_result_flags(std::uint16_t value, bool byte, bool overflow, bool carry) {
    const int sign = byte ? 0x80 : 0x8000;
    const int mask = byte ? 0xFF : 0xFFFF;
    set_flags((value & sign) != 0, (value & mask) == 0, overflow, carry);
  }
  [[nodiscard]] bool flag(std::uint16_t which) const { return (psw_ & which) != 0; }

  // ---- interrupts and traps ----
  bool choose_interrupt() {
    if (trap_ != Trap::None) {
      const Trap trap = trap_;
      trap_ = Trap::None;
      take_trap(trap);
      return true;
    }
    if (flag(kTrace) && !waiting_) {
      enter_user(kTraceVector);
      return true;
    }
    const std::uint8_t requests = link_.interrupt_requests();
    if (requests == 0) {
      return false;
    }
    if ((requests & kVm2PowerFail) != 0 && (psw_ & kConsoleStatus) != kConsoleStatus) {
      static_cast<void>(link_.take_interrupt(kVm2PowerFail));
      enter_user(kPowerFailVector);
    } else if ((requests & kVm2Halt) != 0 && !halt_mode()) {
      enter_halt(kHaltVector);
    } else if ((requests & kVm2Event) != 0 && !flag(kPriority)) {
      static_cast<void>(link_.take_interrupt(kVm2Event));
      enter_user(kEventVector);
    } else if ((requests & kVm2Vectored) != 0 && !flag(kPriority)) {
      enter_user(link_.take_interrupt(kVm2Vectored));
    } else {
      return false;
    }
    return true;
  }

  void take_trap(Trap trap) {
    switch (trap) {
    case Trap::Start:
      enter_halt(0);
      break;
    case Trap::Halt:
      enter_halt(kHaltVector);
      break;
    case Trap::Breakpoint:
      enter_user(kTraceVector);
      break;
    case Trap::InputOutput:
      enter_user(kInputOutputVector);
      break;
    case Trap::Emulator:
      enter_user(kEmulatorVector);
      break;
    case Trap::Programmed:
      enter_user(kTrapVector);
      break;
    case Trap::FloatingPoint:
      enter_halt(kReservedVector);
      break;
    case Trap::BusError: {
      const bool twice = bus_error_;
      bus_error_ = true; // until an instruction is fetched
      if (twice) {
        enter_halt(kDoubleErrorVector);
      } else if (halt_mode()) {
        enter_halt(kBusErrorVector);
      } else {
        enter_user(kBusErrorVector);
      }
      break;
    }
    case Trap::IllegalMode:
      enter_user(kBusErrorVector);
      break;
    default:
      enter_user(kReservedVector);
      break;
    }
  }

  // Nothing goes onto a stack: the copies of PC and PSW hold where to go back to.
  void enter_halt(std::uint16_t vector) {
    waiting_ = false;
    psw_ = static_cast<std::uint16_t>(psw_ | kHaltMode);
    const auto address = static_cast<std::uint16_t>((Link::kSelect & 0xFF00) | vector);
    std::uint16_t new_pc = 0;
    std::uint16_t new_status = 0;
    if (read(address, new_pc) && read(static_cast<std::uint16_t>(address + 2), new_status)) {
      set_psw(new_status);
      set_register(kProgramCounter, new_pc);
    } else {
      trap_ = Trap::BusError;
    }
    time_ += std::max(kTrapTime, bus_busy_);
  }

  void enter_user(std::uint16_t vector) {
    waiting_ = false;
    psw_ = static_cast<std::uint16_t>(psw_ & ~kHaltMode);
    std::uint16_t new_pc = 0;
    std::uint16_t new_status = 0;
    const std::uint16_t old_pc = pc_copy_;
    if (push(psw_copy_) && push(old_pc) && read(vector, new_pc) &&
        read(static_cast<std::uint16_t>(vector + 2), new_status)) {
      set_low_status(new_status);
      set_register(kProgramCounter, new_pc);
    } else {
      trap_ = Trap::BusError;
    }
    time_ += std::max(kTrapTime, bus_busy_);
  }

  // ---- instructions. False: a device didn't reply ----
  bool execute(std::uint16_t code) {
    extra_ = 0;
    const bool byte = (code & 0x8000) != 0;
    switch ((code >> 12) & 7) {
    case 1:
      return byte ? move_byte(code) : move_word(code);
    case 2:
    case 3:
      return compare(code, byte);
    case 4:
    case 5:
      return combine_bits(code, byte);
    case 6:
      return add(code, byte);
    case 7:
      if (byte) {
        trap_ = Trap::Reserved;
        return true;
      }
      return extended(code);
    default:
      return short_code(code, byte);
    }
  }

  [[nodiscard]] static std::size_t source_mode(int code) { return static_cast<std::size_t>((code >> 9) & 7); }
  [[nodiscard]] static std::size_t destination_mode(int code) { return static_cast<std::size_t>((code >> 3) & 7); }
  void take_time(const ByModes& table, int code) {
    length_ = table[source_mode(code)][destination_mode(code)] + extra_;
  }

  bool move_word(int code) {
    std::uint16_t value = 0;
    Operand destination;
    if (!load_source(code, false, value) || !locate(code & 077, false, destination) ||
        !store(destination, false, value)) {
      return false;
    }
    set_result_flags(value, false, false, flag(kCarry));
    take_time(kMoveTime, code);
    return true;
  }
  bool move_byte(int code) {
    std::uint16_t value = 0;
    Operand destination;
    if (!load_source(code, true, value) || !locate(code & 077, true, destination)) {
      return false;
    }
    if (destination.in_register) {
      set_register(destination.number, extend_sign(value));
    } else {
      std::uint16_t old = 0; // the chip reads the word before it writes a byte of it
      if (!load(destination, true, old) || !store(destination, true, value)) {
        return false;
      }
    }
    set_result_flags(value, true, false, flag(kCarry));
    take_time(kModifyTime, code);
    return true;
  }
  static std::uint16_t extend_sign(std::uint16_t value) {
    return static_cast<std::uint16_t>((value & 0x80) != 0 ? value | 0xFF00 : value & 0xFF);
  }

  bool compare(int code, bool byte) { // CMP, BIT
    std::uint16_t left = 0;
    std::uint16_t right = 0;
    Operand destination;
    if (!load_source(code, byte, left) || !locate(code & 077, byte, destination) || !load(destination, byte, right)) {
      return false;
    }
    if ((code & 0x1000) != 0) {
      set_result_flags(static_cast<std::uint16_t>(left & right), byte, false, flag(kCarry));
    } else {
      const int sign = byte ? 0x80 : 0x8000;
      const auto result = static_cast<std::uint16_t>(left - right);
      set_result_flags(result, byte, ((left ^ right) & (left ^ result) & sign) != 0, left < right);
    }
    take_time(kCompareTime, code);
    return true;
  }

  bool combine_bits(int code, bool byte) { // BIC, BIS
    std::uint16_t mask = 0;
    std::uint16_t value = 0;
    Operand destination;
    if (!load_source(code, byte, mask) || !locate(code & 077, byte, destination) || !load(destination, byte, value)) {
      return false;
    }
    value = static_cast<std::uint16_t>((code & 0x1000) != 0 ? value | mask : value & ~mask);
    if (!store(destination, byte, value)) {
      return false;
    }
    set_result_flags(value, byte, false, flag(kCarry));
    take_time(kModifyTime, code);
    return true;
  }

  bool add(int code, bool subtract) {
    std::uint16_t left = 0;
    std::uint16_t right = 0;
    Operand destination;
    if (!load_source(code, false, left) || !locate(code & 077, false, destination) ||
        !load(destination, false, right)) {
      return false;
    }
    const auto result = static_cast<std::uint16_t>(subtract ? right - left : right + left);
    if (!store(destination, false, result)) {
      return false;
    }
    constexpr int kSign = 0x8000;
    if (subtract) {
      set_result_flags(result, false, ((right ^ left) & (right ^ result) & kSign) != 0, right < left);
    } else {
      set_result_flags(result, false, (~(right ^ left) & (right ^ result) & kSign) != 0, result < left);
    }
    take_time(kModifyTime, code);
    return true;
  }

  // ---- MUL, DIV, ASH, ASHC, XOR, FIS and SOB ----
  bool extended(int code) {
    const int number = (code >> 6) & 7;
    const int low_number = number | 1;
    const std::uint16_t high = registers_[static_cast<std::size_t>(number)];
    const std::uint16_t low = registers_[static_cast<std::size_t>(low_number)];
    switch ((code >> 9) & 7) {
    case 4:
      return exclusive_or(code, high);
    case 5:
      trap_ = (code & 0x01E0) == 0 && (Link::kSelect & 0x80) == 0 ? Trap::FloatingPoint : Trap::Reserved;
      return true;
    case 6:
      trap_ = Trap::Reserved;
      return true;
    case 7:
      loop(code, number);
      return true;
    default:
      break;
    }
    Operand operand;
    std::uint16_t value = 0;
    if (!locate(code & 077, false, operand) || !load(operand, false, value)) {
      return false;
    }
    const int operand_time =
        operand.in_register ? 0 : kCompareTime[0][destination_mode(code)] - kCompareTime[0][0] + kExtendedMemoryTime;
    switch ((code >> 9) & 7) {
    case 0:
      multiply(number, static_cast<std::int16_t>(high), static_cast<std::int16_t>(value));
      break;
    case 1:
      divide(number, high, low, static_cast<std::int16_t>(value));
      break;
    case 2:
      shift(number, high, value);
      break;
    default:
      shift_double(number, high, low, value);
      break;
    }
    length_ += operand_time;
    return true;
  }

  void multiply(int number, std::int32_t left, std::int32_t right) {
    const std::int32_t product = left * right;
    const auto bits = static_cast<std::uint32_t>(product);
    set_register(number, static_cast<std::uint16_t>(bits >> 16));
    set_register(number | 1, static_cast<std::uint16_t>(bits & 0xFFFF));
    set_flags(product < 0, product == 0, false, product > 0x7FFF || product < -0x8000);
    length_ = kMultiplyTime;
  }

  void divide(int number, std::uint16_t high, std::uint16_t low, std::int32_t divisor) {
    length_ = kDivideTime;
    if (divisor == 0) {
      set_flags(false, false, true, true);
      return;
    }
    const auto dividend = static_cast<std::int64_t>(static_cast<std::int32_t>((std::uint32_t{high} << 16) | low));
    const std::int64_t quotient = dividend / divisor;
    if (quotient > 0x7FFF || quotient < -0x8000) {
      set_flags(false, false, true, false);
      return;
    }
    set_register(number | 1, static_cast<std::uint16_t>((dividend % divisor) & 0xFFFF));
    set_register(number, static_cast<std::uint16_t>(quotient & 0xFFFF));
    set_flags(quotient < 0, quotient == 0, false, false);
  }

  // The count is six bits with a sign: positive to the left.
  static int shift_count(std::uint16_t value) {
    const int count = value & 077;
    return count >= 040 ? count - 0100 : count;
  }
  static int shift_time(int count) { return kShiftPlaceTime * (count >= 0 ? count : -count - 1); }

  void shift(int number, std::uint16_t value, std::uint16_t count_word) {
    const int count = shift_count(count_word);
    std::uint32_t bits = value;
    bool carry = false;
    const bool overflow = shift_bits(bits, count, 0x8000, carry);
    set_register(number, static_cast<std::uint16_t>(bits));
    set_flags((bits & 0x8000) != 0, bits == 0, overflow, carry);
    length_ = kShiftTime + shift_time(count);
  }
  void shift_double(int number, std::uint16_t high, std::uint16_t low, std::uint16_t count_word) {
    const int count = shift_count(count_word);
    std::uint32_t bits = (std::uint32_t{high} << 16) | low;
    bool carry = false;
    const bool overflow = shift_bits(bits, count, 0x80000000u, carry);
    set_register(number, static_cast<std::uint16_t>(bits >> 16));
    set_register(number | 1, static_cast<std::uint16_t>(bits & 0xFFFF));
    set_flags((bits & 0x80000000u) != 0, bits == 0, overflow, carry);
    length_ = kDoubleShiftTime + shift_time(count);
  }
  // Returns whether the sign changed on the way.
  static bool shift_bits(std::uint32_t& bits, int count, std::uint32_t sign, bool& carry) {
    const std::uint32_t mask = sign | (sign - 1);
    bool overflow = false;
    for (; count > 0; --count) {
      carry = (bits & sign) != 0;
      bits = (bits << 1) & mask;
      overflow = overflow || carry != ((bits & sign) != 0);
    }
    for (; count < 0; ++count) {
      carry = (bits & 1) != 0;
      bits = (bits >> 1) | (bits & sign);
    }
    return overflow;
  }

  bool exclusive_or(int code, std::uint16_t mask) {
    Operand operand;
    std::uint16_t value = 0;
    if (!locate(code & 077, false, operand) || !load(operand, false, value)) {
      return false;
    }
    value = static_cast<std::uint16_t>(value ^ mask);
    if (!store(operand, false, value)) {
      return false;
    }
    set_result_flags(value, false, false, flag(kCarry));
    length_ = kModifyTime[0][destination_mode(code)];
    return true;
  }

  void loop(int code, int number) { // SOB
    const auto count = static_cast<std::uint16_t>(registers_[static_cast<std::size_t>(number)] - 1);
    set_register(number, count);
    length_ = kLastLoopTime;
    if (count != 0) {
      set_register(kProgramCounter, static_cast<std::uint16_t>(registers_[kProgramCounter] - 2 * (code & 077)));
      refill();
      length_ = kLoopTime;
    }
  }

  // ---- branches, traps, and the instructions with one operand ----
  bool short_code(int code, bool byte) {
    if ((code & 0x0F00) >= 0x0100 && (code & 0x0F00) < 0x0800) {
      branch(code, byte);
      return true;
    }
    if (byte && (code & 0x0F00) == 0) {
      branch(code, byte);
      return true;
    }
    const int group = (code >> 6) & 077;
    if (group >= 040 && group < 050) { // 004000: JSR; 104000: EMT and TRAP
      if (byte) {
        trap_ = (code & 0x0100) != 0 ? Trap::Programmed : Trap::Emulator;
        return true;
      }
      return call(code);
    }
    if (group >= 050 && group < 064) {
      return modify(code, byte);
    }
    switch (group) {
    case 064:
      return byte ? set_status(code) : mark(code);
    case 067:
      return byte ? get_status(code) : sign_extend(code);
    case 0:
      return system_code(code); // with bit 15 these are branches
    case 1:
      return jump(code);
    case 2:
      return return_or_flags(code);
    case 3:
      return swap_bytes(code);
    default:
      return reserved();
    }
  }
  bool reserved() {
    trap_ = Trap::Reserved;
    return true;
  }

  void branch(int code, bool upper) {
    const bool negative = flag(kNegative);
    const bool zero = flag(kZero);
    const bool overflow = flag(kOverflow);
    const bool carry = flag(kCarry);
    bool taken = false;
    switch (((code >> 9) & 3) | (upper ? 4 : 0)) {
    case 0: // BR; bit 8 alone: BR has no opposite
      taken = true;
      break;
    case 1: // BNE, BEQ
      taken = !zero;
      break;
    case 2: // BGE, BLT
      taken = negative == overflow;
      break;
    case 3: // BGT, BLE
      taken = !zero && negative == overflow;
      break;
    case 4: // BPL, BMI
      taken = !negative;
      break;
    case 5: // BHI, BLOS
      taken = !zero && !carry;
      break;
    case 6: // BVC, BVS
      taken = !overflow;
      break;
    default: // BCC, BCS
      taken = !carry;
      break;
    }
    const bool opposite = (code & 0x0100) != 0 && (upper || (code & 0x0600) != 0);
    length_ = kNoBranchTime;
    if (taken != opposite) {
      const int offset = static_cast<std::int8_t>(static_cast<std::uint8_t>(code & 0xFF));
      set_register(kProgramCounter, static_cast<std::uint16_t>(registers_[kProgramCounter] + 2 * offset));
      refill();
      length_ = kBranchTime;
    }
  }

  // CLR, COM, INC, DEC, NEG, ADC, SBC, TST, ROR, ROL, ASR, ASL
  bool modify(int code, bool byte) {
    enum { kClear = 050, kInvert, kIncrement, kDecrement, kNegate, kAddCarry, kSubtractCarry, kTest, kRotateRight };
    enum { kRotateLeft = kRotateRight + 1, kShiftRight, kShiftLeft };
    const int operation = (code >> 6) & 077;
    Operand operand;
    std::uint16_t value = 0;
    if (!locate(code & 077, byte, operand)) {
      return false;
    }
    const bool blind = operation == kClear && !byte; // the only one that doesn't read first
    if (!blind && !load(operand, byte, value)) {
      return false;
    }
    const int sign = byte ? 0x80 : 0x8000;
    const int mask = byte ? 0xFF : 0xFFFF;
    const int old_carry = flag(kCarry) ? 1 : 0;
    int result = value;
    bool overflow = false;
    bool carry = old_carry != 0;
    switch (operation) {
    case kClear:
      result = 0;
      carry = false;
      break;
    case kInvert:
      result = ~value & mask;
      carry = true;
      break;
    case kIncrement:
      result = (value + 1) & mask;
      overflow = result == sign;
      break;
    case kDecrement:
      result = (value - 1) & mask;
      overflow = value == sign;
      break;
    case kNegate:
      result = -value & mask;
      overflow = result == sign;
      carry = result != 0;
      break;
    case kAddCarry:
      result = (value + old_carry) & mask;
      overflow = old_carry != 0 && result == sign;
      carry = old_carry != 0 && result == 0;
      break;
    case kSubtractCarry:
      result = (value - old_carry) & mask;
      overflow = old_carry != 0 && value == sign;
      carry = old_carry != 0 && value == 0;
      break;
    case kTest:
      carry = false;
      break;
    case kRotateRight:
      result = (value >> 1) | (old_carry != 0 ? sign : 0);
      carry = (value & 1) != 0;
      break;
    case kRotateLeft:
      result = ((value << 1) & mask) | old_carry;
      carry = (value & sign) != 0;
      break;
    case kShiftRight:
      result = (value >> 1) | (value & sign);
      carry = (value & 1) != 0;
      break;
    default:
      result = (value << 1) & mask;
      carry = (value & sign) != 0;
      break;
    }
    if (operation >= kRotateRight) {
      overflow = ((result & sign) != 0) != carry;
    }
    if (operation != kTest && !store(operand, byte, static_cast<std::uint16_t>(result))) {
      return false;
    }
    set_result_flags(static_cast<std::uint16_t>(result), byte, overflow, carry);
    const ByModes& table = operation == kTest ? kCompareTime : blind ? kMoveTime : kModifyTime;
    length_ = table[0][destination_mode(code)];
    return true;
  }

  bool swap_bytes(int code) {
    Operand operand;
    std::uint16_t value = 0;
    if (!locate(code & 077, false, operand) || !load(operand, false, value)) {
      return false;
    }
    value = static_cast<std::uint16_t>((value << 8) | (value >> 8));
    if (!store(operand, false, value)) {
      return false;
    }
    set_result_flags(value, true, false, false);
    length_ = kModifyTime[0][destination_mode(code)];
    return true;
  }
  bool sign_extend(int code) {
    Operand operand;
    const bool negative = flag(kNegative);
    if (!locate(code & 077, false, operand) ||
        !store(operand, false, static_cast<std::uint16_t>(negative ? 0xFFFF : 0))) {
      return false;
    }
    set_flags(negative, !negative, false, flag(kCarry));
    length_ = kMoveTime[0][destination_mode(code)];
    return true;
  }
  bool set_status(int code) { // MTPS: all but the trace bit
    Operand operand;
    std::uint16_t value = 0;
    if (!locate(code & 077, true, operand) || !load(operand, true, value)) {
      return false;
    }
    set_low_status((psw_ & kTrace) | (value & ~kTrace));
    copy_pc();
    length_ = kSetStatusTime[destination_mode(code)];
    return true;
  }
  bool get_status(int code) { // MFPS
    const auto value = static_cast<std::uint16_t>(psw_ & 0xFF);
    Operand operand;
    if (!locate(code & 077, true, operand)) {
      return false;
    }
    if (operand.in_register) {
      set_register(operand.number, extend_sign(value));
    } else {
      std::uint16_t old = 0;
      if (!load(operand, true, old) || !store(operand, true, value)) {
        return false;
      }
    }
    set_result_flags(value, true, false, flag(kCarry));
    length_ = kModifyTime[0][destination_mode(code)];
    return true;
  }

  // ---- jumps ----
  void jump_to(std::uint16_t address, std::size_t mode) {
    set_register(kProgramCounter, address);
    if (mode >= 6) {
      bus_busy_ += link_.bus_time(address, halt_mode(), K1801Vm2Cycle::Read) != 0 ? kIndexedJumpBusTime : 0;
    } else {
      refill();
    }
    length_ = kJumpTime[mode];
  }
  bool jump(int code) {
    Operand target;
    if (!locate(code & 077, false, target)) {
      return false;
    }
    if (target.in_register) {
      trap_ = Trap::IllegalMode;
      return true;
    }
    jump_to(target.address, destination_mode(code));
    return true;
  }
  bool call(int code) {
    Operand target;
    if (!locate(code & 077, false, target)) {
      return false;
    }
    if (target.in_register) {
      trap_ = Trap::IllegalMode;
      return true;
    }
    const int link = (code >> 6) & 7;
    const bool pushed = push(registers_[static_cast<std::size_t>(link)]);
    set_register(link, registers_[kProgramCounter]);
    jump_to(target.address, destination_mode(code));
    length_ += kCallTime;
    return pushed;
  }
  bool mark(int code) {
    registers_[kStackPointer] = static_cast<std::uint16_t>(registers_[kProgramCounter] + 2 * (code & 077));
    set_register(kProgramCounter, registers_[5]);
    refill();
    length_ = kMarkTime;
    return pop(registers_[5]);
  }
  bool return_or_flags(int code) { // RTS and the condition codes
    if ((code & 077) < 010) {
      const int link = code & 7;
      set_register(kProgramCounter, registers_[static_cast<std::size_t>(link)]);
      std::uint16_t value = 0;
      if (!pop(value)) {
        return false;
      }
      set_register(link, value);
      refill();
      length_ = kReturnTime;
      return true;
    }
    if ((code & 077) < 040) {
      return reserved();
    }
    const int flags = code & kArithmeticFlags;
    set_low_status((code & 0x10) != 0 ? psw_ | flags : psw_ & ~flags);
    length_ = kFlagTime;
    return true;
  }

  // ---- 000000 to 000077 ----
  bool system_code(int code) {
    switch (code) {
    case 0:
      trap_ = Trap::Halt;
      return true;
    case 1:
      waiting_ = true;
      return true;
    case 2:
      return interrupt_return(false);
    case 3:
      trap_ = Trap::Breakpoint;
      return true;
    case 4:
      trap_ = Trap::InputOutput;
      return true;
    case 5:
      link_.bus_reset();
      length_ = kResetTime;
      return true;
    case 6:
      return interrupt_return(true);
    default:
      break;
    }
    if (code < 010 || code > 037 || !halt_mode()) {
      return reserved();
    }
    return console_code(code);
  }

  bool interrupt_return(bool step) { // RTI, RTT
    std::uint16_t address = 0;
    std::uint16_t status = 0;
    if (!pop(address)) {
      return false;
    }
    set_register(kProgramCounter, address);
    if (!pop(status)) {
      return false;
    }
    if (address < kUserSpaceEnd) {
      set_low_status(status);
    } else {
      set_psw(status);
    }
    single_step_ = step && (status & kTrace) != 0;
    refill();
    length_ = kInterruptReturnTime;
    return true;
  }

  // The HALT mode's own instructions.
  bool console_code(int code) {
    auto& result = registers_[0];
    length_ = kFlagTime;
    if (code < 020) { // START, and STEP from 000014 on
      const std::uint16_t status = psw_copy_;
      set_register(kProgramCounter, pc_copy_);
      set_psw(status);
      single_step_ = code >= 014;
      refill();
    } else if (code == 020) { // RSEL
      if constexpr (requires(Link& link) { link.select_register(); }) {
        result = link_.select_register();
      } else {
        result = Link::kSelect;
      }
    } else if (code == 021) { // MFUS: MOV (R5)+,R0 from the USER mode's space
      const std::uint16_t address = registers_[5];
      registers_[5] = static_cast<std::uint16_t>(address + 2);
      length_ = kMoveTime[2][0];
      return read(address, false, result);
    } else if (code < 024) { // RCPC
      result = pc_copy_;
    } else if (code < 030) { // RCPS
      result = psw_copy_;
    } else if (code == 030) {
      normalise();
    } else if (code == 031) { // MTUS: MOV R0,-(R5) to the USER mode's space
      registers_[5] = static_cast<std::uint16_t>(registers_[5] - 2);
      length_ = kMoveTime[0][4];
      return write(registers_[5], false, result);
    } else if (code < 034) { // WCPC
      pc_copy_ = result;
    } else { // WCPS
      psw_copy_ = static_cast<std::uint16_t>(result & kStatusBits);
    }
    return true;
  }

  // 000030, a step of the floating point program: shifts R1 to R3 left until R2 has its bit 7 set, counting in R0.
  void normalise() {
    constexpr std::uint16_t kDone = 0x80;
    const int carry = flag(kCarry) ? 1 : 0;
    registers_[0] = 0;
    while (((registers_[0] | registers_[2]) & kDone) == 0) {
      registers_[1] = static_cast<std::uint16_t>(registers_[1] << 1);
      registers_[2] = extend_sign(static_cast<std::uint16_t>(((registers_[2] & 0xFF) << 1) | carry));
      registers_[3] = static_cast<std::uint16_t>((registers_[3] << 1) | carry);
      ++registers_[0];
      length_ += kShiftPlaceTime;
    }
    set_flags(false, registers_[0] == 0, false, false);
  }

  static constexpr int kImmediate = 027; // (PC)+

  Link& link_;
  std::array<std::uint16_t, 8> registers_{};
  std::uint16_t psw_ = kStartStatus;
  std::uint16_t pc_copy_ = 0; // follow PC and PSW except in the HALT mode at priority 4
  std::uint16_t psw_copy_ = kStartStatus;
  std::int64_t time_ = 0;
  Trap trap_ = Trap::None;
  bool waiting_ = false;
  bool single_step_ = false;
  bool bus_error_ = false;

  // of the instruction that runs
  int length_ = 0;
  int bus_busy_ = 0;
  int extra_ = 0;
};

} // namespace vitrine::devices
