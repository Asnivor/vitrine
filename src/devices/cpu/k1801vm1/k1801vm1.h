// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/k1801vm1/k1801vm1_timer.h"
#include "devices/cpu/k1801vm1/pdp11_disassembler.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The reply a bus device never gives: the processor waits 64 clocks and traps through vector 4.
inline constexpr std::int64_t kK1801NoReply = -1;

// What an 1801VM1 asks of the machine around it. All times are in halves of the processor's clock, counted from power
// on: an even time is a falling edge, an odd one a rising edge. The machine catches its other hardware up to the time
// it is given; the times of successive calls never go back.
//
//   std::int64_t read_reply(std::uint16_t address, std::int64_t strobe);
//   std::int64_t write_reply(std::uint16_t address, std::int64_t strobe);
//     When the processor takes the device's reply to DIN or DOUT, raised at `strobe`, or kK1801NoReply. A device that
//     answers at once gives strobe + kReadAtOnce or strobe + kWriteAtOnce.
//   std::uint16_t read_word(std::uint16_t address, std::int64_t time);          // the address may be odd: ignore bit 0
//   void write_word(std::uint16_t address, std::uint16_t value, std::int64_t time);
//   void write_byte(std::uint16_t address, std::uint8_t value, std::int64_t time);
//     The chip drives the other half of the bus with zeros, which is what a device that ignores the byte signal takes.
//   std::uint8_t interrupt_requests(std::int64_t time);                         // K1801Vm1Request bits
//   std::uint16_t take_interrupt(K1801Vm1Request request, std::int64_t time);   // the vector of a vectored one
//   void bus_reset(std::int64_t time);                                          // the INIT line
//   void instruction(std::uint16_t pc);                                         // before each, for debugging

enum K1801Vm1Request : std::uint8_t {
  kK1801Halt = 0x01,     // IRQ1: the console interrupt, not maskable
  kK1801Radial2 = 0x02,  // IRQ2: vector 100
  kK1801Radial3 = 0x04,  // IRQ3: vector 270
  kK1801Vectored = 0x08, // VIRQ: the device gives its vector
};

// The 1801VM1 (К1801ВМ1), the 16-bit microprocessor of the Soviet home and school computers of the 1980s: a PDP-11
// without the EIS multiply and shift instructions, on a multiplexed bus with a handshake.
//
// Everything is timed as the chip does it: an instruction is a chain of microcode steps of 2, 3 or 5 clocks, bus cycles
// run beside them, the next instruction is fetched while the last one still computes, and a step that needs the bus or
// its data waits for it. The chains, the bus handshake and the odd behaviour come from the published description of the
// chip and its reverse-engineered model (github.com/1801BM1/cpu11), read for facts; the timing was checked against that
// model over thousands of random programs and against Y. Zaltsman's measurements on a BK-0010-01 (see the README).
//
// This is the VM1A: undefined codes, MUL among them, trap through vector 10.
template <class Link>
class K1801Vm1 {
public:
  static constexpr std::int64_t kReadAtOnce = 4;
  static constexpr std::int64_t kWriteAtOnce = 5;

  enum Flag : std::uint16_t {
    kCarry = 0x0001,
    kOverflow = 0x0002,
    kZero = 0x0004,
    kNegative = 0x0008,
    kTrace = 0x0010,
    kPriority = 0x0080, // masks IRQ2, IRQ3 and VIRQ
  };
  static constexpr int kStackPointer = 6;
  static constexpr int kProgramCounter = 7;
  static constexpr Pdp11Codes kCodes = Pdp11Codes::Vm1; // for a debugger

  explicit K1801Vm1(Link& link) : link_(link) {}

  // DCLO and ACLO: the start address is the high byte of the system register, 177716.
  void power_on() {
    registers_.fill(0);
    timer_.power_on();
    restart();
  }
  void restart() {
    psw_ = kStartStatus;
    waiting_ = false;
    dead_ = false;
    carry_hidden_ = false;
    pending_ = Pending::None;
    release_bus();
    time_ += kStartDelay;
    time_ += time_ & 1;
    timer_.bus_reset(time_ / 2);
    link_.bus_reset(time_);
    std::uint16_t start = 0;
    if (!read(kSystemRegister, Strobe::Late, Wait::No, start)) {
      release_bus();
    }
    wait_for_data();
    compute();
    compute();
    registers_[kProgramCounter] = static_cast<std::uint16_t>(start & 0xFF00);
    if (!fetch_last()) {
      bus_error();
    }
  }

  // One instruction, or one step of waiting, or the entry to one interrupt.
  void step() {
    if (dead_) {
      enter_console(kDoubleErrorVector);
      return;
    }
    if (waiting_) {
      sample_ = time_ + 1;
      time_ += kStep;
      choose_pending();
      if (pending_ == Pending::None) {
        return;
      }
      waiting_ = false;
      registers_[kProgramCounter] += 2; // take_pending() expects a word fetched ahead
    }
    if (pending_ != Pending::None) {
      take_pending();
      return;
    }
    link_.instruction(instruction_address());
    const std::uint16_t code = instruction_;
    carry_was_hidden_ = carry_hidden_;
    carry_hidden_ = false;
    trace_now_ = false;
    if (!execute(code)) {
      bus_error();
      return;
    }
    if (dead_ || waiting_) {
      return;
    }
    if (trace_now_) {
      pending_ = Pending::TraceUnfetched;
    } else if ((psw_ & (kTrace | kNoInterrupts)) == kTrace && code != kRttCode) {
      pending_ = Pending::Trace;
    } else {
      choose_pending();
    }
  }

  [[nodiscard]] std::int64_t time() const { return time_; }
  [[nodiscard]] std::uint16_t register_value(int number) const { return registers_[static_cast<std::size_t>(number)]; }
  // Where the next instruction is: the program counter is already past its first word.
  [[nodiscard]] std::uint16_t instruction_address() const {
    return static_cast<std::uint16_t>(registers_[kProgramCounter] - 2);
  }
  [[nodiscard]] std::uint16_t psw() const { return psw_; }
  [[nodiscard]] bool waiting() const { return waiting_; }
  // A bus error while entering a trap, with nothing at the console addresses either: only a restart helps.
  [[nodiscard]] bool dead() const { return dead_; }

  // For a debugger and for a machine that loads a program: `word` is what the address holds.
  void set_register(int number, std::uint16_t value) { registers_[static_cast<std::size_t>(number)] = value; }
  void set_psw(std::uint16_t value) { psw_ = static_cast<std::uint16_t>(value & 0xFF); }
  void continue_at(std::uint16_t address, std::uint16_t word) {
    registers_[kProgramCounter] = static_cast<std::uint16_t>(address + 2);
    instruction_ = word;
    waiting_ = false;
    pending_ = Pending::None;
  }
  // Let time pass, for a machine that does the work of a loop itself.
  void skip(std::int64_t half_clocks) { time_ += half_clocks; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("k1801vm1", 1, [&] {
      archive.sync_array("registers", std::span(registers_));
      archive.sync("psw", psw_);
      archive.sync("time", time_);
      archive.sync("sync", sync_);
      archive.sync("fall", fall_);
      archive.sync("data", data_);
      archive.sync("written", written_);
      archive.sync("instruction", instruction_);
      archive.sync("waiting", waiting_);
      archive.sync("dead", dead_);
      archive.sync("carry_hidden", carry_hidden_);
      archive.sync("pending", pending_);
      timer_.sync_state(archive);
    });
  }

private:
  enum class Pending : std::uint8_t { None, Trace, TraceUnfetched, Halt, Radial2, Radial3, Vectored };
  enum class Strobe : std::uint8_t { Early, Late }; // where in its step the address or the data is ready
  enum class Wait : std::uint8_t { No, ForData };   // the step needs the word being read
  enum class Access : std::uint8_t { Read, Write, Modify };

  // Lengths in half clocks.
  static constexpr std::int64_t kShortStep = 4; // a step without the ALU
  static constexpr std::int64_t kStep = 6;
  static constexpr std::int64_t kLongStep = 10;  // a step whose flags choose the next one
  static constexpr std::int64_t kDataToStep = 5; // from the data's arrival to the end of the step that waited
  static constexpr std::int64_t kDataToNextInstruction = 3;
  static constexpr std::int64_t kDataToBusFree = 3;
  static constexpr std::int64_t kBusGap = 2;
  static constexpr std::int64_t kInternalWrite = 3; // the chip answers itself, with no synchroniser in the way
  static constexpr std::int64_t kTimeout = 126;     // the bus monitor's count
  static constexpr std::int64_t kStartDelay = 72;
  static constexpr std::int64_t kResetLength = 2 * 1129; // INIT, then as long again before the next fetch
  static constexpr std::int64_t kVectorCycle = 4;        // the acknowledge cycle's extra time
  static constexpr std::int64_t kLongAgo = -1000;

  static constexpr std::uint16_t kStartStatus = 0340;
  static constexpr std::uint16_t kRttCode = 0000006;
  // Two bits of the status that only the console mode's vectors and START can set. With either, a bus error goes to the
  // console and not through vector 4; the first also holds up every interrupt and the trace trap, the second IRQ1.
  static constexpr std::uint16_t kNoInterrupts = 0002000;
  static constexpr std::uint16_t kNoConsoleInterrupt = 0004000;
  static constexpr std::uint16_t kConsoleStatus = kNoInterrupts | kNoConsoleInterrupt;
  static constexpr std::uint16_t kSystemRegister = 0177716;
  static constexpr std::uint16_t kSavedStatus = 0177676;
  static constexpr std::uint16_t kSavedCounter = 0177674;
  static constexpr std::uint16_t kConsoleMode = 0000010; // in the system register
  static constexpr std::uint16_t kInternalBase = 0177700;
  static constexpr std::uint16_t kSelectLines = 0177714; // SEL2 at 177714, SEL1 at 177716
  static constexpr std::uint16_t kBusErrorVector = 0000004;
  static constexpr std::uint16_t kReservedVector = 0000010;
  static constexpr std::uint16_t kTraceVector = 0000014;
  static constexpr std::uint16_t kIotVector = 0000020;
  static constexpr std::uint16_t kEmtVector = 0000030;
  static constexpr std::uint16_t kTrapVector = 0000034;
  static constexpr std::uint16_t kRadial2Vector = 0000100;
  static constexpr std::uint16_t kRadial3Vector = 0000270;
  static constexpr std::uint16_t kConsoleVectors = 0160000;
  static constexpr std::uint16_t kHaltVector = 0160002;
  static constexpr std::uint16_t kDoubleErrorVector = 0160006;

  // ---- the microcode's steps ----
  void compute(std::int64_t length = kStep) { time_ += length; }
  void wait_for_data() { time_ = std::max(time_ + kStep, data_ + kDataToStep); }
  // A step that uses the bus register, which an unfinished write still holds.
  void use_bus_register() { time_ = std::max(time_ + kStep, written_ + kDataToStep); }

  void release_bus() {
    sync_ = kLongAgo;
    fall_ = kLongAgo;
    data_ = kLongAgo;
    written_ = kLongAgo;
  }
  [[nodiscard]] static std::int64_t strobe_before(Strobe strobe) { return strobe == Strobe::Early ? 3 : 1; }

  // The step that sends an address. One address may queue behind the bus cycle under way; a second holds the microcode
  // up until that cycle ends.
  void send_address(Strobe strobe, Wait wait) {
    std::int64_t end = std::max(time_ + kStep, sync_ + kStep);
    if (wait == Wait::ForData) {
      end = std::max(end, data_ + kDataToStep);
    }
    const std::int64_t sent = end - strobe_before(strobe);
    const std::int64_t bus_free = fall_;
    sync_ = std::max(sent + 3, bus_free + kBusGap);
    time_ = sent < bus_free ? std::max(end, bus_free) : end;
  }

  [[nodiscard]] bool fail(std::int64_t strobe) {
    time_ = strobe + kTimeout + ((strobe & 1) != 0 ? 9 : 8);
    release_bus();
    return false;
  }

  [[nodiscard]] bool read(std::uint16_t address, Strobe strobe, Wait wait, std::uint16_t& value) {
    send_address(strobe, wait);
    const std::int64_t din = sync_ + 1;
    if (is_internal(address)) {
      data_ = din + kReadAtOnce;
      value = read_internal(address);
    } else {
      const std::int64_t reply = link_.read_reply(address, din);
      if (reply == kK1801NoReply) {
        return fail(din);
      }
      data_ = reply;
      value = link_.read_word(address, reply);
    }
    fall_ = data_ + kDataToBusFree;
    return true;
  }
  [[nodiscard]] bool read_operand(std::uint16_t address, Strobe strobe, Wait wait, bool byte, std::uint16_t& value) {
    if (!read(address, strobe, wait, value)) {
      return false;
    }
    if (byte) {
      value = (address & 1) != 0 ? static_cast<std::uint16_t>(value >> 8) : static_cast<std::uint16_t>(value & 0xFF);
    }
    return true;
  }
  void start_write(std::uint16_t address, Strobe strobe, Wait wait) {
    send_address(strobe, wait);
    write_address_ = address;
    modifying_ = false;
  }
  // The step that hands over the data of a write, or of the second half of a read-modify-write.
  [[nodiscard]] bool finish_write(std::uint16_t value, Strobe strobe, Wait wait, bool byte) {
    std::int64_t end = std::max(time_ + kStep, written_ + kDataToStep);
    if (wait == Wait::ForData) {
      end = std::max(end, data_ + kDataToStep);
    }
    time_ = end;
    const std::int64_t ready = end - strobe_before(strobe) + 1;
    const std::int64_t dout = std::max(ready, modifying_ ? data_ + 1 : sync_ + 2);
    if (is_internal(write_address_)) {
      written_ = dout + kInternalWrite;
      write_internal(write_address_, value, byte, dout);
    } else {
      const std::int64_t reply = link_.write_reply(write_address_, dout);
      if (reply == kK1801NoReply) {
        return fail(dout);
      }
      written_ = reply;
      if (byte) {
        link_.write_byte(write_address_, static_cast<std::uint8_t>(value & 0xFF), dout);
      } else {
        link_.write_word(write_address_, value, dout);
      }
    }
    fall_ = written_ + kDataToBusFree;
    return true;
  }
  [[nodiscard]] bool push(std::uint16_t value) {
    registers_[kStackPointer] -= 2;
    start_write(registers_[kStackPointer], Strobe::Late, Wait::No);
    return finish_write(value, Strobe::Early, Wait::No, false);
  }

  [[nodiscard]] static bool is_internal(std::uint16_t address) { return (address & 0177760) == kInternalBase; }
  // The chip's own registers answer at 177700 to 177712; the two select lines, 177714 and 177716, are the machine's.
  [[nodiscard]] std::uint16_t read_internal(std::uint16_t address) {
    const std::int64_t clock = data_ / 2;
    switch (address & 0177776) {
    case 0177700:
      return 0177740;
    case 0177702:
      return 0177777;
    case 0177704:
      return 0177440;
    case 0177706:
      return timer_.limit();
    case 0177710:
      return timer_.count(clock);
    case 0177712:
      return timer_.control(clock);
    default:
      return link_.read_word(address, data_);
    }
  }
  // They take no notice of the byte signal: the other byte is written as zero. What is behind the select lines sees
  // the signal and decides for itself.
  void write_internal(std::uint16_t address, std::uint16_t value, bool byte, std::int64_t dout) {
    const bool selected = (address & 0177774) == kSelectLines;
    if (selected && byte) {
      link_.write_byte(address, static_cast<std::uint8_t>(value & 0xFF), dout);
      return;
    }
    if (selected) {
      link_.write_word(static_cast<std::uint16_t>(address & 0177776), value, dout);
      return;
    }
    if (byte) {
      value = (address & 1) != 0 ? static_cast<std::uint16_t>(value << 8) : static_cast<std::uint16_t>(value & 0xFF);
    }
    const std::int64_t clock = dout / 2;
    switch (address & 0177776) {
    case 0177706:
      timer_.set_limit(value, clock);
      break;
    case 0177712:
      timer_.set_control(value, clock);
      break;
    default:
      break;
    }
  }

  // ---- fetching ----
  [[nodiscard]] bool fetch() {
    const std::uint16_t address = registers_[kProgramCounter];
    registers_[kProgramCounter] += 2;
    return read(address, Strobe::Early, Wait::No, instruction_);
  }
  // The last step of an instruction whose successor is being fetched already.
  void last_step() {
    sample_ = time_ + 2;
    wait_for_data();
  }
  // The last step of any other: it fetches.
  [[nodiscard]] bool fetch_last() {
    sample_ = time_ + 2;
    if (!fetch()) {
      return false;
    }
    time_ = std::max(time_, data_ + kDataToNextInstruction);
    return true;
  }
  // The end of an instruction that wrote a register. When that is the program counter the word already fetched is the
  // wrong one.
  [[nodiscard]] bool finish_register(int target) {
    if (target == kProgramCounter) {
      compute();
      return fetch_last();
    }
    last_step();
    return true;
  }

  // ---- traps ----
  // Only the low byte of the status comes back from memory; the console mode's vectors bring two more bits.
  [[nodiscard]] bool enter(std::uint16_t vector, std::int64_t extra = 0) {
    const std::uint16_t status = psw_;
    const std::uint16_t counter = registers_[kProgramCounter];
    if (!push(status)) {
      registers_[kStackPointer] -= 2; // the microcode has already moved on to the second push
      return false;
    }
    if (!push(counter)) {
      return false;
    }
    use_bus_register();
    return load_vector(vector, extra);
  }
  [[nodiscard]] bool load_vector(std::uint16_t vector, std::int64_t extra) {
    time_ += extra;
    std::uint16_t counter = 0;
    std::uint16_t status = 0;
    if (!read(vector, Strobe::Late, Wait::ForData, counter)) {
      return false;
    }
    wait_for_data();
    if (!read(static_cast<std::uint16_t>(vector + 2), Strobe::Late, Wait::No, status)) {
      return false;
    }
    wait_for_data();
    compute();
    compute(kShortStep);
    registers_[kProgramCounter] = counter;
    psw_ = static_cast<std::uint16_t>(status & (vector >= kConsoleVectors ? kConsoleStatus | 0xFF : 0xFF));
    return fetch_last();
  }

  void bus_error() {
    if ((psw_ & kConsoleStatus) != 0 && save_for_console() && load_vector(kHaltVector, 0)) {
      after_entry();
      return;
    }
    if (!enter(kBusErrorVector)) {
      dead_ = true;
      return;
    }
    after_entry();
  }
  void after_entry() {
    if ((psw_ & (kTrace | kNoInterrupts)) == kTrace) {
      pending_ = Pending::Trace;
    } else {
      choose_pending();
    }
  }

  // The console mode saves the status and the counter at 177676 and 177674 and takes a vector of 160000 and up.
  // In a machine that has nothing at 177676 the attempt ends as a bus error, which is how HALT and the BK's STOP key
  // come to trap through vector 4.
  [[nodiscard]] bool save_for_console() {
    std::uint16_t system_word = 0;
    if (!read(kSystemRegister, Strobe::Late, Wait::No, system_word)) {
      return false;
    }
    write_address_ = kSystemRegister;
    modifying_ = true;
    if (!finish_write(static_cast<std::uint16_t>(system_word | kConsoleMode), Strobe::Late, Wait::ForData, false)) {
      return false;
    }
    start_write(kSavedStatus, Strobe::Late, Wait::No);
    if (!finish_write(psw_, Strobe::Early, Wait::No, false)) {
      return false;
    }
    start_write(kSavedCounter, Strobe::Late, Wait::No);
    if (!finish_write(registers_[kProgramCounter], Strobe::Early, Wait::No, false)) {
      return false;
    }
    use_bus_register();
    return true;
  }
  void enter_console(std::uint16_t vector) {
    const bool was_dead = dead_;
    if (save_for_console() && load_vector(vector, 0)) {
      dead_ = false;
      after_entry();
    } else if (!was_dead) {
      bus_error();
    }
  }

  void choose_pending() {
    pending_ = Pending::None;
    const std::uint8_t requests = link_.interrupt_requests(sample_);
    if (requests == 0 || (psw_ & kNoInterrupts) != 0) {
      return;
    }
    if ((requests & kK1801Halt) != 0 && (psw_ & kNoConsoleInterrupt) == 0) {
      pending_ = Pending::Halt;
    } else if ((psw_ & kPriority) != 0) {
      return;
    } else if ((requests & kK1801Radial2) != 0) {
      pending_ = Pending::Radial2;
    } else if ((requests & kK1801Radial3) != 0) {
      pending_ = Pending::Radial3;
    } else if ((requests & kK1801Vectored) != 0) {
      pending_ = Pending::Vectored;
    }
  }
  void take_pending() {
    const Pending what = pending_;
    pending_ = Pending::None;
    if (what != Pending::TraceUnfetched) {
      registers_[kProgramCounter] -= 2; // the word fetched is not used
    }
    std::uint16_t vector = kTraceVector;
    std::int64_t extra = 0;
    switch (what) {
    case Pending::Halt:
      link_.take_interrupt(kK1801Halt, time_);
      enter_console(kHaltVector);
      return;
    case Pending::Radial2:
      link_.take_interrupt(kK1801Radial2, time_);
      vector = kRadial2Vector;
      break;
    case Pending::Radial3:
      link_.take_interrupt(kK1801Radial3, time_);
      vector = kRadial3Vector;
      break;
    case Pending::Vectored:
      vector = link_.take_interrupt(kK1801Vectored, time_);
      extra = kVectorCycle;
      break;
    default:
      break;
    }
    if (!enter(vector, extra)) {
      bus_error();
      return;
    }
    after_entry();
  }

  // ---- operands ----
  [[nodiscard]] static std::uint16_t step_size(int mode, int reg, bool byte) {
    return byte && reg < kStackPointer && (mode == 2 || mode == 4) ? std::uint16_t{1} : std::uint16_t{2};
  }
  [[nodiscard]] bool access(Access kind, std::uint16_t address, Strobe strobe, Wait wait, bool byte,
                            std::uint16_t& value) {
    if (kind == Access::Write) {
      start_write(address, strobe, wait);
      return true;
    }
    if (!read_operand(address, strobe, wait, byte, value)) {
      return false;
    }
    write_address_ = address;
    modifying_ = kind == Access::Modify;
    return true;
  }
  [[nodiscard]] bool indexed_address(int reg, std::uint16_t& address) {
    const std::uint16_t counter = registers_[kProgramCounter];
    registers_[kProgramCounter] += 2;
    std::uint16_t offset = 0;
    if (!read(counter, Strobe::Early, Wait::No, offset)) {
      return false;
    }
    address = static_cast<std::uint16_t>(offset + registers_[static_cast<std::size_t>(reg)]);
    return true;
  }
  // The operand of modes 1 to 7. The destination of any instruction spends a step more on modes 2 and 4.
  [[nodiscard]] bool operand(int mode, int reg, Access kind, bool byte, bool destination, std::uint16_t& value) {
    std::uint16_t& index = registers_[static_cast<std::size_t>(reg)];
    std::uint16_t address = 0;
    switch (mode) {
    case 1:
      return access(kind, index, Strobe::Early, Wait::No, byte, value);
    case 2:
      address = index;
      index += step_size(mode, reg, byte);
      if (!access(kind, address, Strobe::Early, Wait::No, byte, value)) {
        return false;
      }
      break;
    case 4:
      index -= step_size(mode, reg, byte);
      if (!access(kind, index, Strobe::Late, Wait::No, byte, value)) {
        return false;
      }
      break;
    case 3:
      address = index;
      index += 2;
      if (!read(address, Strobe::Early, Wait::No, address)) {
        return false;
      }
      return access(kind, address, Strobe::Late, Wait::ForData, byte, value);
    case 5:
      index -= 2;
      if (!read(index, Strobe::Late, Wait::No, address)) {
        return false;
      }
      return access(kind, address, Strobe::Late, Wait::ForData, byte, value);
    default:
      if (!indexed_address(reg, address)) {
        return false;
      }
      if (mode == 7 && !read(address, Strobe::Late, Wait::ForData, address)) {
        return false;
      }
      return access(kind, address, Strobe::Late, Wait::ForData, byte, value);
    }
    if (destination) {
      compute();
    }
    return true;
  }
  // The program counter has moved past the instruction fetched ahead when an instruction reads it as a register.
  [[nodiscard]] std::uint16_t register_after_fetch(int reg) const {
    const std::uint16_t value = registers_[static_cast<std::size_t>(reg)];
    return reg == kProgramCounter ? static_cast<std::uint16_t>(value - 2) : value;
  }

  // ---- flags ----
  void set_flag(Flag which, bool on) {
    if (on) {
      psw_ |= which;
    } else {
      psw_ &= static_cast<std::uint16_t>(~which);
    }
  }
  [[nodiscard]] bool flag(Flag which) const { return (psw_ & which) != 0; }
  void set_result_flags(std::uint16_t value, bool byte) {
    set_flag(kNegative, (value & sign_bit(byte)) != 0);
    set_flag(kZero, (value & value_mask(byte)) == 0);
  }
  [[nodiscard]] static std::uint16_t sign_bit(bool byte) {
    return byte ? std::uint16_t{0x0080} : std::uint16_t{0x8000};
  }
  [[nodiscard]] static std::uint16_t value_mask(bool byte) {
    return byte ? std::uint16_t{0x00FF} : std::uint16_t{0xFFFF};
  }
  [[nodiscard]] static std::uint16_t extend(std::uint16_t value) {
    return (value & 0x80) != 0 ? static_cast<std::uint16_t>(value | 0xFF00) : static_cast<std::uint16_t>(value & 0xFF);
  }

  // ---- instructions ----
  enum Operation : int { kMove = 1, kCompare, kBitTest, kBitClear, kBitSet, kAdd };

  [[nodiscard]] bool execute(std::uint16_t code) {
    const bool byte = (code & 0x8000) != 0;
    const int operation = (code >> 12) & 7;
    const int source_mode = (code >> 9) & 7;
    const int source_register = (code >> 6) & 7;
    const int mode = (code >> 3) & 7;
    const int reg = code & 7;
    if (operation >= kMove && operation <= kAdd) {
      return two_operands(operation, byte, source_mode, source_register, mode, reg);
    }
    if (operation == 7) {
      if (!byte && source_mode == 4) {
        return exclusive_or(source_register, mode, reg);
      }
      if (!byte && source_mode == 7) {
        return subtract_one_and_branch(source_register, code & 077);
      }
      return reserved();
    }
    // 0xxxxx and 10xxxx
    const int group = (code >> 6) & 0777;
    if (group >= 0050 && group <= 0063) {
      return one_operand(group, byte, mode, reg);
    }
    if (group == 0067) {
      return byte ? move_from_status(mode, reg) : one_operand(group, false, mode, reg);
    }
    if (group == 0064) {
      return byte ? move_to_status(mode, reg) : mark(code & 077);
    }
    if (group >= 0040 && group <= 0047) {
      if (byte) {
        return trap(group < 0044 ? kEmtVector : kTrapVector);
      }
      return mode == 0 ? trap(kBusErrorVector) : jump_to_subroutine(source_register, mode, reg);
    }
    if (group < 0040 && (byte || group >= 0004)) {
      return branch(((code >> 8) & 7) | (byte ? 8 : 0), code & 0xFF);
    }
    if (byte) {
      return reserved();
    }
    if (group == 0003) {
      return swap_bytes(mode, reg);
    }
    if (group == 0001) {
      return mode == 0 ? trap(kBusErrorVector) : jump(mode, reg);
    }
    if (group == 0002) {
      if (mode == 0) {
        return return_from_subroutine(reg);
      }
      return mode >= 4 ? change_flags(code) : reserved();
    }
    switch (code) {
    case 0000000:
      return halt();
    case 0000001:
      return wait_for_interrupt();
    case 0000002:
      return return_from_interrupt(false);
    case 0000003:
      return trap(kTraceVector);
    case 0000004:
      return trap(kIotVector);
    case 0000005:
      return reset();
    case 0000006:
      return return_from_interrupt(true);
    case 0000010:
    case 0000011:
    case 0000012:
    case 0000013:
    case 0000014:
    case 0000015:
    case 0000016:
    case 0000017:
      return leave_console();
    default:
      return reserved();
    }
  }

  [[nodiscard]] bool trap(std::uint16_t vector) {
    compute(kShortStep);
    return enter(vector);
  }
  [[nodiscard]] bool reserved() {
    compute(kLongStep);
    return enter(kReservedVector);
  }

  std::uint16_t combine(int operation, bool byte, std::uint16_t source, std::uint16_t destination) {
    const std::uint16_t mask = value_mask(byte);
    std::uint16_t result = 0;
    if (operation == kAdd) { // SUB is the byte form of ADD
      if (byte) {
        result = static_cast<std::uint16_t>(destination - source);
        set_flag(kCarry, destination < source);
        set_flag(kOverflow, ((source ^ destination) & (destination ^ result) & 0x8000) != 0);
      } else {
        const std::uint32_t sum = static_cast<std::uint32_t>(source) + destination;
        result = static_cast<std::uint16_t>(sum & 0xFFFF);
        set_flag(kCarry, sum > 0xFFFF);
        set_flag(kOverflow, (~(source ^ destination) & (source ^ result) & 0x8000) != 0);
      }
      set_result_flags(result, false);
      return result;
    }
    source = static_cast<std::uint16_t>(source & mask);
    destination = static_cast<std::uint16_t>(destination & mask);
    if (operation == kCompare) {
      result = static_cast<std::uint16_t>((source - destination) & mask);
      set_flag(kCarry, source < destination);
      set_flag(kOverflow, ((source ^ destination) & (source ^ result) & sign_bit(byte)) != 0);
      set_result_flags(result, byte);
      return result;
    }
    switch (operation) {
    case kMove:
      result = source;
      break;
    case kBitTest:
      result = static_cast<std::uint16_t>(source & destination);
      break;
    case kBitClear:
      result = static_cast<std::uint16_t>(destination & ~source);
      break;
    default:
      result = static_cast<std::uint16_t>(source | destination);
      break;
    }
    set_flag(kOverflow, false);
    set_result_flags(result, byte);
    return result;
  }

  [[nodiscard]] bool two_operands(int operation, bool byte, int source_mode, int source_register, int mode, int reg) {
    const bool byte_operands = byte && operation != kAdd;
    std::uint16_t source = 0;
    if (source_mode == 0) {
      if (mode == 0) {
        if (!fetch()) {
          return false;
        }
        return two_operands_register(operation, byte, register_after_fetch(source_register), reg,
                                     source_register == kProgramCounter);
      }
      compute(kShortStep);
      source = registers_[static_cast<std::size_t>(source_register)];
      compute();
      compute();
    } else {
      compute(kShortStep);
      if (!operand(source_mode, source_register, Access::Read, byte_operands, false, source)) {
        return false;
      }
      wait_for_data();
      if (mode == 0) {
        if (!fetch()) {
          return false;
        }
        return two_operands_register(operation, byte, source, reg, false);
      }
    }

    std::uint16_t destination = 0;
    if (operation == kMove) {
      if (!operand(mode, reg, Access::Write, byte_operands, true, destination)) {
        return false;
      }
      if (!finish_write(source, Strobe::Late, Wait::ForData, byte_operands)) {
        return false;
      }
      combine(operation, byte, source, 0);
      use_bus_register();
      return fetch_last();
    }
    if (operation == kCompare || operation == kBitTest) {
      if (!operand(mode, reg, Access::Read, byte_operands, true, destination)) {
        return false;
      }
      wait_for_data();
      combine(operation, byte, source, destination);
      return fetch_last();
    }
    if (!operand(mode, reg, Access::Modify, byte_operands, true, destination)) {
      return false;
    }
    if (!finish_write(combine(operation, byte, source, destination), Strobe::Late, Wait::ForData, byte_operands)) {
      return false;
    }
    return fetch_last();
  }
  // An instruction that names the program counter, on either side, throws away the word fetched ahead. MOVB PC,Rn is
  // the exception: it steps the counter back but runs the word it has, so the next instruction runs twice.
  [[nodiscard]] bool two_operands_register(int operation, bool byte, std::uint16_t source, int reg, bool from_counter) {
    const std::uint16_t destination = register_after_fetch(reg);
    if (from_counter && reg != kProgramCounter) {
      registers_[kProgramCounter] -= 2;
    }
    if (operation == kMove && byte) {
      return extended_result(source, reg);
    }
    const std::uint16_t result = combine(operation, byte, source, destination);
    if (operation == kCompare || operation == kBitTest) {
      result_unused(reg);
    } else {
      registers_[static_cast<std::size_t>(reg)] =
          byte && operation != kAdd ? static_cast<std::uint16_t>((destination & 0xFF00) | result) : result;
    }
    if (operation != kCompare && operation != kAdd && !from_counter) {
      keep_carry_hidden(reg);
    }
    return finish_register(from_counter ? kProgramCounter : reg);
  }
  // MOVB and MFPS extend the sign into the register's high byte with a second pass through the ALU. The status word
  // gets the right flags, but a conditional branch straight after sees the carry as clear. Instructions on registers
  // that leave the carry alone keep it so; any other instruction in between puts it right.
  [[nodiscard]] bool extended_result(std::uint16_t value, int reg) {
    compute(kLongStep);
    set_result_flags(value, true);
    set_flag(kOverflow, false);
    registers_[static_cast<std::size_t>(reg)] = extend(value);
    carry_hidden_ = true;
    return finish_register(reg);
  }

  void keep_carry_hidden(int reg) {
    if (reg != kProgramCounter) {
      carry_hidden_ = carry_was_hidden_;
    }
  }

  [[nodiscard]] bool exclusive_or(int source_register, int mode, int reg) {
    std::uint16_t destination = 0;
    if (mode == 0) {
      if (!fetch()) {
        return false;
      }
      const auto result = static_cast<std::uint16_t>(register_after_fetch(reg) ^ register_after_fetch(source_register));
      set_flag(kOverflow, false);
      set_result_flags(result, false);
      if (source_register == kProgramCounter) {
        registers_[kProgramCounter] -= 2;
        registers_[static_cast<std::size_t>(reg)] = result;
        return finish_register(kProgramCounter);
      }
      registers_[static_cast<std::size_t>(reg)] = result;
      keep_carry_hidden(reg);
      return finish_register(reg);
    }
    compute(kShortStep);
    const std::uint16_t source = registers_[static_cast<std::size_t>(source_register)];
    compute();
    if (!operand(mode, reg, Access::Modify, false, true, destination)) {
      return false;
    }
    const auto result = static_cast<std::uint16_t>(destination ^ source);
    set_flag(kOverflow, false);
    set_result_flags(result, false);
    if (!finish_write(result, Strobe::Late, Wait::ForData, false)) {
      return false;
    }
    return fetch_last();
  }

  [[nodiscard]] bool subtract_one_and_branch(int reg, int offset) {
    compute(kShortStep);
    compute(kLongStep);
    compute();
    std::uint16_t& counter = registers_[static_cast<std::size_t>(reg)];
    --counter;
    if (counter != 0) {
      registers_[kProgramCounter] -= static_cast<std::uint16_t>(2 * offset);
    }
    return fetch_last();
  }

  std::uint16_t change(int group, bool byte, std::uint16_t value) {
    const std::uint16_t mask = value_mask(byte);
    const std::uint16_t sign = sign_bit(byte);
    const std::uint16_t carry = flag(kCarry) ? 1 : 0;
    value &= mask;
    std::uint16_t result = 0;
    switch (group) {
    case 0050: // CLR
      set_result_flags(0, byte);
      set_flag(kOverflow, false);
      set_flag(kCarry, false);
      return 0;
    case 0051: // COM
      result = static_cast<std::uint16_t>(~value & mask);
      set_flag(kOverflow, false);
      set_flag(kCarry, true);
      break;
    case 0052: // INC
      result = static_cast<std::uint16_t>((value + 1) & mask);
      set_flag(kOverflow, result == sign);
      break;
    case 0053: // DEC
      result = static_cast<std::uint16_t>((value - 1) & mask);
      set_flag(kOverflow, value == sign);
      break;
    case 0054: // NEG
      result = static_cast<std::uint16_t>(-value & mask);
      set_flag(kOverflow, result == sign);
      set_flag(kCarry, result != 0);
      break;
    case 0055: // ADC
      result = static_cast<std::uint16_t>((value + carry) & mask);
      set_flag(kOverflow, carry != 0 && result == sign);
      set_flag(kCarry, carry != 0 && result == 0);
      break;
    case 0056: // SBC
      result = static_cast<std::uint16_t>((value - carry) & mask);
      set_flag(kOverflow, carry != 0 && value == sign);
      set_flag(kCarry, carry != 0 && result == mask);
      break;
    case 0057: // TST
      set_result_flags(value, byte);
      set_flag(kOverflow, false);
      set_flag(kCarry, false);
      return value;
    case 0060: // ROR
      result = static_cast<std::uint16_t>((value >> 1) | (carry != 0 ? sign : 0));
      return shifted(result, byte, (value & 1) != 0);
    case 0061: // ROL
      result = static_cast<std::uint16_t>(((value << 1) | carry) & mask);
      return shifted(result, byte, (value & sign) != 0);
    case 0062: // ASR
      result = static_cast<std::uint16_t>((value >> 1) | (value & sign));
      return shifted(result, byte, (value & 1) != 0);
    case 0063: // ASL
      result = static_cast<std::uint16_t>((value << 1) & mask);
      return shifted(result, byte, (value & sign) != 0);
    default: // SXT
      result = flag(kNegative) ? std::uint16_t{0xFFFF} : std::uint16_t{0};
      set_flag(kZero, result == 0);
      set_flag(kOverflow, false);
      return result;
    }
    set_result_flags(result, byte);
    return result;
  }
  [[nodiscard]] std::uint16_t shifted(std::uint16_t result, bool byte, bool carry) {
    set_result_flags(result, byte);
    set_flag(kCarry, carry);
    set_flag(kOverflow, flag(kNegative) != carry);
    return result;
  }

  [[nodiscard]] bool one_operand(int group, bool byte, int mode, int reg) {
    const bool test_only = group == 0057;
    std::uint16_t value = 0;
    if (mode == 0) {
      if (!fetch()) {
        return false;
      }
      value = register_after_fetch(reg);
      const std::uint16_t result = change(group, byte, value);
      if (test_only) {
        result_unused(reg);
      } else {
        registers_[static_cast<std::size_t>(reg)] =
            byte ? static_cast<std::uint16_t>((value & 0xFF00) | result) : result;
      }
      if (group == 0052 || group == 0053 || group == 0067) {
        keep_carry_hidden(reg);
      }
      compute(kShortStep);
      return finish_register(reg);
    }
    compute(kShortStep);
    if (test_only) {
      if (!operand(mode, reg, Access::Read, byte, true, value)) {
        return false;
      }
      wait_for_data();
      change(group, byte, value);
      return fetch_last();
    }
    if (!operand(mode, reg, Access::Modify, byte, true, value)) {
      return false;
    }
    if (!finish_write(change(group, byte, value), Strobe::Late, Wait::ForData, byte)) {
      return false;
    }
    return fetch_last();
  }
  void result_unused(int reg) {
    if (reg == kProgramCounter) {
      registers_[kProgramCounter] -= 2;
    }
  }

  [[nodiscard]] bool swap_bytes(int mode, int reg) {
    const auto swap = [this](std::uint16_t value) {
      const auto result = static_cast<std::uint16_t>((value >> 8) | (value << 8));
      set_result_flags(result, true);
      set_flag(kOverflow, false);
      set_flag(kCarry, false);
      return result;
    };
    if (mode == 0) {
      if (!fetch()) {
        return false;
      }
      registers_[static_cast<std::size_t>(reg)] = swap(register_after_fetch(reg));
      compute();
      return finish_register(reg);
    }
    compute(kShortStep);
    std::uint16_t value = 0;
    if (!operand(mode, reg, Access::Modify, false, true, value)) {
      return false;
    }
    if (!finish_write(swap(value), Strobe::Late, Wait::ForData, false)) {
      return false;
    }
    compute();
    return fetch_last();
  }

  [[nodiscard]] bool move_from_status(int mode, int reg) {
    const auto status = static_cast<std::uint16_t>(psw_ & 0xFF);
    if (mode == 0) {
      if (!fetch()) {
        return false;
      }
      return extended_result(status, reg);
    }
    compute(kShortStep);
    std::uint16_t unused = 0;
    if (!operand(mode, reg, Access::Modify, true, true, unused)) {
      return false;
    }
    set_result_flags(status, true);
    set_flag(kOverflow, false);
    if (!finish_write(status, Strobe::Late, Wait::ForData, true)) {
      return false;
    }
    return fetch_last();
  }
  // Everything but the trace bit. From a register it fetches the next instruction twice.
  [[nodiscard]] bool move_to_status(int mode, int reg) {
    std::uint16_t value = 0;
    if (mode == 0) {
      if (!fetch()) {
        return false;
      }
      registers_[kProgramCounter] -= 2;
      value = registers_[static_cast<std::size_t>(reg)];
      use_bus_register();
    } else {
      compute(kShortStep);
      if (!operand(mode, reg, Access::Read, true, true, value)) {
        return false;
      }
      wait_for_data();
    }
    compute();
    compute();
    constexpr std::uint16_t kWritable = 0xEF;
    psw_ = static_cast<std::uint16_t>((psw_ & ~kWritable) | (value & kWritable));
    return fetch_last();
  }

  [[nodiscard]] bool change_flags(std::uint16_t code) {
    if (!fetch()) {
      return false;
    }
    compute();
    const auto flags = static_cast<std::uint16_t>(code & 0x0F);
    if ((code & 0x10) != 0) {
      psw_ |= flags;
    } else {
      psw_ &= static_cast<std::uint16_t>(~flags);
    }
    last_step();
    return true;
  }

  [[nodiscard]] bool branch(int condition, int offset) {
    const bool carry = flag(kCarry) && !carry_was_hidden_;
    const bool zero = flag(kZero);
    const bool less = flag(kNegative) != flag(kOverflow);
    bool taken = false;
    switch (condition) {
    case 1:
      taken = true;
      break; // BR
    case 2:
      taken = !zero;
      break; // BNE
    case 3:
      taken = zero;
      break; // BEQ
    case 4:
      taken = !less;
      break; // BGE
    case 5:
      taken = less;
      break; // BLT
    case 6:
      taken = !less && !zero;
      break; // BGT
    case 7:
      taken = less || zero;
      break; // BLE
    case 8:
      taken = !flag(kNegative);
      break; // BPL
    case 9:
      taken = flag(kNegative);
      break; // BMI
    case 10:
      taken = !carry && !zero;
      break; // BHI
    case 11:
      taken = carry || zero;
      break; // BLOS
    case 12:
      taken = !flag(kOverflow);
      break; // BVC
    case 13:
      taken = flag(kOverflow);
      break; // BVS
    case 14:
      taken = !carry;
      break; // BCC
    case 15:
      taken = carry;
      break; // BCS
    default:
      break;
    }
    compute(kShortStep);
    compute();
    if (taken) {
      registers_[kProgramCounter] += static_cast<std::uint16_t>(2 * extend(static_cast<std::uint16_t>(offset)));
    }
    return fetch_last();
  }

  // Where JMP and JSR go.
  [[nodiscard]] bool jump_address(int mode, int reg, std::uint16_t& address) {
    std::uint16_t& index = registers_[static_cast<std::size_t>(reg)];
    switch (mode) {
    case 1:
      compute();
      address = index;
      return true;
    case 2:
      compute();
      compute();
      address = index;
      index += 2;
      return true;
    case 4:
      compute();
      compute();
      index -= 2;
      address = index;
      return true;
    case 3:
      address = index;
      index += 2;
      if (!read(address, Strobe::Early, Wait::No, address)) {
        return false;
      }
      break;
    case 5:
      index -= 2;
      if (!read(index, Strobe::Late, Wait::No, address)) {
        return false;
      }
      break;
    default:
      if (!indexed_address(reg, address)) {
        return false;
      }
      if (mode == 7 && !read(address, Strobe::Late, Wait::ForData, address)) {
        return false;
      }
      break;
    }
    wait_for_data();
    return true;
  }
  [[nodiscard]] bool jump(int mode, int reg) {
    compute(kShortStep);
    std::uint16_t address = 0;
    if (!jump_address(mode, reg, address)) {
      return false;
    }
    compute();
    compute();
    registers_[kProgramCounter] = address;
    return fetch_last();
  }
  [[nodiscard]] bool jump_to_subroutine(int link_register, int mode, int reg) {
    compute(kShortStep);
    std::uint16_t address = 0;
    if (!jump_address(mode, reg, address)) {
      return false;
    }
    compute();
    std::uint16_t& saved = registers_[static_cast<std::size_t>(link_register)];
    registers_[kStackPointer] -= 2;
    start_write(registers_[kStackPointer], Strobe::Late, Wait::No);
    if (!finish_write(saved, Strobe::Late, Wait::No, false)) {
      return false;
    }
    compute();
    compute();
    saved = registers_[kProgramCounter];
    registers_[kProgramCounter] = address;
    return fetch_last();
  }
  [[nodiscard]] bool pop(std::uint16_t& value) {
    const std::uint16_t address = registers_[kStackPointer];
    registers_[kStackPointer] += 2;
    if (!read(address, Strobe::Early, Wait::No, value)) {
      return false;
    }
    wait_for_data();
    return true;
  }
  [[nodiscard]] bool return_from_subroutine(int reg) {
    compute(kShortStep);
    compute();
    compute();
    registers_[kProgramCounter] = registers_[static_cast<std::size_t>(reg)];
    std::uint16_t value = 0;
    if (!pop(value)) {
      return false;
    }
    registers_[static_cast<std::size_t>(reg)] = value;
    return fetch_last();
  }
  [[nodiscard]] bool mark(int words) {
    use_bus_register();
    compute();
    compute();
    registers_[kStackPointer] = static_cast<std::uint16_t>(registers_[kProgramCounter] + 2 * words);
    registers_[kProgramCounter] = registers_[5];
    std::uint16_t value = 0;
    if (!pop(value)) {
      return false;
    }
    registers_[5] = value;
    return fetch_last();
  }
  // RTI traps at once when it brings the trace bit back; RTT lets one instruction through first.
  [[nodiscard]] bool return_from_interrupt(bool trace_later) {
    std::uint16_t counter = 0;
    std::uint16_t status = 0;
    if (!pop(counter) || !pop(status)) {
      return false;
    }
    compute(kLongStep);
    registers_[kProgramCounter] = counter;
    psw_ = static_cast<std::uint16_t>(status & 0xFF);
    if (!trace_later && flag(kTrace)) {
      compute(kShortStep);
      trace_now_ = true;
      return true;
    }
    return fetch_last();
  }

  [[nodiscard]] bool reset() {
    compute(kShortStep);
    timer_.bus_reset(time_ / 2);
    link_.bus_reset(time_);
    compute(kLongStep);
    compute(kResetLength);
    return fetch_last();
  }
  [[nodiscard]] bool wait_for_interrupt() {
    compute();
    compute(kShortStep);
    waiting_ = true;
    return true;
  }
  [[nodiscard]] bool halt() {
    compute(kShortStep);
    return save_for_console() && load_vector(kHaltVector, 0);
  }
  // 10 to 17, START and STEP: out of the console mode, with what was saved there.
  [[nodiscard]] bool leave_console() {
    compute();
    std::uint16_t counter = 0;
    std::uint16_t status = 0;
    std::uint16_t system_word = 0;
    if (!read(kSavedCounter, Strobe::Late, Wait::No, counter)) {
      return false;
    }
    wait_for_data();
    if (!read(kSavedStatus, Strobe::Late, Wait::No, status)) {
      return false;
    }
    wait_for_data();
    if (!read(kSystemRegister, Strobe::Early, Wait::No, system_word)) {
      return false;
    }
    write_address_ = kSystemRegister;
    modifying_ = true;
    if (!finish_write(static_cast<std::uint16_t>(system_word & ~kConsoleMode), Strobe::Late, Wait::ForData, false)) {
      return false;
    }
    registers_[kProgramCounter] = counter;
    psw_ = static_cast<std::uint16_t>(status & (kConsoleStatus | 0xFF));
    return fetch_last();
  }

  Link& link_;
  std::array<std::uint16_t, 8> registers_{};
  std::uint16_t psw_ = 0;
  std::uint16_t instruction_ = 0; // the word fetched ahead
  std::int64_t time_ = 0;         // when the next microcode step begins

  // The bus: the last cycle's address, end, data and written data.
  std::int64_t sync_ = kLongAgo;
  std::int64_t fall_ = kLongAgo;
  std::int64_t data_ = kLongAgo;
  std::int64_t written_ = kLongAgo;
  std::uint16_t write_address_ = 0;
  bool modifying_ = false;

  std::int64_t sample_ = 0;       // when the interrupt lines were looked at
  bool waiting_ = false;          // WAIT
  bool dead_ = false;             // a double error, going round for ever
  bool carry_hidden_ = false;     // since a MOVB or MFPS to a register
  bool carry_was_hidden_ = false; // as this instruction began
  bool trace_now_ = false;        // RTI brought the trace bit back
  Pending pending_ = Pending::None;
  K1801Vm1Timer timer_;
};

} // namespace vitrine::devices
