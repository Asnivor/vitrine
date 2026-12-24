// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Intel's MCS-51 microcontrollers: the 8051 and the ROM-less 8031 with 128 bytes of RAM. The RM Nimbus has an 8031 for
// its network and settings. Vitrine's own, written from Intel's "MCS-51 Family of Single Chip Microcomputers User's
// Manual": the instruction set with its cycle counts, the four register banks, the bit space, the two timers in their
// four modes, the serial port and the five interrupts in two priorities.
//
// Each step() runs one instruction, or an interrupt's call, and returns the machine cycles it took (one is twelve clock
// periods). The serial port works in whole characters: one sent takes as long as its bits do and then sets TI, and one
// that comes from outside is given to receive().
//
// Link is the machine's wiring, called directly (no virtual dispatch):
//   std::uint8_t port_in(int port);                          // P0 to P3: the pins as the outside world drives them
//   void port_out(int port, std::uint8_t value);             // the port's latch was written
//   std::uint8_t external_read(std::uint16_t address);       // MOVX
//   void external_write(std::uint16_t address, std::uint8_t value);
//   void serial_out(std::uint8_t value, bool ninth);         // a character has been sent
// The interrupt pins and the timers' inputs are P3's bits 2 to 5, looked at once an instruction.
template <class Link>
class Mcs51 {
public:
  static constexpr std::size_t kRamBytes = 128;

  Mcs51(Link link, std::span<const std::uint8_t> rom) : link_(link) { set_rom(rom); }

  // The size of the ROM is a power of two, and the program counter wraps in it.
  void set_rom(std::span<const std::uint8_t> rom) {
    rom_ = rom;
    rom_mask_ = rom.empty() ? 0 : static_cast<std::uint16_t>(rom.size() - 1);
  }

  // The RST pin. The internal RAM keeps what it has.
  void reset() {
    program_counter_ = 0;
    accumulator_ = 0;
    b_ = 0;
    status_ = 0;
    stack_pointer_ = 7;
    data_pointer_ = 0;
    ports_.fill(0xFF);
    interrupt_priority_ = 0;
    interrupt_enable_ = 0;
    timer_mode_ = 0;
    timer_control_ = 0;
    timers_.fill(0);
    serial_control_ = 0;
    power_control_ = 0;
    low_in_service_ = false;
    high_in_service_ = false;
    hold_interrupts_ = false;
    send_bits_ = 0;
    pins_ = 0xFF;
    for (int port = 0; port < 4; ++port) {
      link_.port_out(port, 0xFF);
    }
  }

  int step() {
    sample_pins();
    if (!hold_interrupts_) {
      if (const int source = waiting_interrupt(); source >= 0) {
        take_interrupt(source);
        run_timers(2);
        return 2;
      }
    }
    hold_interrupts_ = false;
    const int cycles = (power_control_ & kIdle) != 0 ? 1 : execute(fetch());
    run_timers(cycles);
    return cycles;
  }

  // A character on the serial input. Lost if the receiver is off, or the last one hasn't been taken (RI still set), or
  // if it isn't an address and the receiver waits for one (SM2).
  void receive(std::uint8_t value, bool ninth) {
    if ((serial_control_ & kReceiverOn) == 0 || (serial_control_ & kReceived) != 0) {
      return;
    }
    if ((serial_control_ & kAddressesOnly) != 0 && !ninth) {
      return;
    }
    receive_buffer_ = value;
    serial_control_ =
        static_cast<std::uint8_t>((serial_control_ & ~kReceivedNinth) | (ninth ? kReceivedNinth : 0) | kReceived);
  }

  // ---- inspection ----
  [[nodiscard]] std::uint16_t pc() const { return program_counter_; }
  void set_pc(std::uint16_t value) { program_counter_ = value; }
  [[nodiscard]] std::uint8_t a() const { return accumulator_; }
  void set_a(std::uint8_t value) { accumulator_ = value; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  [[nodiscard]] std::uint8_t psw() const { return static_cast<std::uint8_t>(status_ | parity()); }
  [[nodiscard]] std::uint8_t sp() const { return stack_pointer_; }
  [[nodiscard]] std::uint16_t dptr() const { return data_pointer_; }
  [[nodiscard]] std::uint8_t port(int index) const { return ports_[static_cast<std::size_t>(index)]; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  // A special function register by its address, without what reading it does.
  [[nodiscard]] std::uint8_t special(std::uint8_t address) { return read_special(address, false); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("Mcs51", 1, [&] {
      archive.sync("pc", program_counter_);
      archive.sync("a", accumulator_);
      archive.sync("b", b_);
      archive.sync("psw", status_);
      archive.sync("sp", stack_pointer_);
      archive.sync("dptr", data_pointer_);
      archive.sync_array("ports", std::span(ports_));
      archive.sync("ip", interrupt_priority_);
      archive.sync("ie", interrupt_enable_);
      archive.sync("tmod", timer_mode_);
      archive.sync("tcon", timer_control_);
      archive.sync_array("timers", std::span(timers_));
      archive.sync("scon", serial_control_);
      archive.sync("pcon", power_control_);
      archive.sync("receive_buffer", receive_buffer_);
      archive.sync("send_buffer", send_buffer_);
      archive.sync("send_ninth", send_ninth_);
      archive.sync("send_bits", send_bits_);
      archive.sync("send_time", send_time_);
      archive.sync("pins", pins_);
      archive.sync("low_in_service", low_in_service_);
      archive.sync("high_in_service", high_in_service_);
      archive.sync("hold_interrupts", hold_interrupts_);
      archive.sync_array("ram", std::span(ram_));
    });
  }

private:
  // PSW
  static constexpr std::uint8_t kCarry = 0x80;
  static constexpr std::uint8_t kAuxiliary = 0x40;
  static constexpr std::uint8_t kBank = 0x18;
  static constexpr std::uint8_t kOverflow = 0x04;
  // TCON
  static constexpr std::uint8_t kOverflow1 = 0x80;
  static constexpr std::uint8_t kRun1 = 0x40;
  static constexpr std::uint8_t kOverflow0 = 0x20;
  static constexpr std::uint8_t kRun0 = 0x10;
  static constexpr std::uint8_t kEdge1 = 0x08; // IE1: the pin has asked
  static constexpr std::uint8_t kOnEdge1 = 0x04;
  static constexpr std::uint8_t kEdge0 = 0x02;
  static constexpr std::uint8_t kOnEdge0 = 0x01;
  // TMOD, for timer 0; timer 1's are four bits higher
  static constexpr std::uint8_t kGate = 0x08;
  static constexpr std::uint8_t kCounter = 0x04;
  static constexpr std::uint8_t kModeBits = 0x03;
  // SCON
  static constexpr std::uint8_t kAddressesOnly = 0x20;
  static constexpr std::uint8_t kReceiverOn = 0x10;
  static constexpr std::uint8_t kSendNinth = 0x08;
  static constexpr std::uint8_t kReceivedNinth = 0x04;
  static constexpr std::uint8_t kSent = 0x02;
  static constexpr std::uint8_t kReceived = 0x01;
  // PCON
  static constexpr std::uint8_t kDoubleRate = 0x80;
  static constexpr std::uint8_t kIdle = 0x01;
  // IE
  static constexpr std::uint8_t kAllInterrupts = 0x80;
  // P3
  static constexpr std::uint8_t kPinInt0 = 0x04;
  static constexpr std::uint8_t kPinInt1 = 0x08;
  static constexpr std::uint8_t kPinTimer0 = 0x10;
  static constexpr std::uint8_t kPinTimer1 = 0x20;

  enum Special : std::uint8_t {
    kP0 = 0x80,
    kSp = 0x81,
    kDpl = 0x82,
    kDph = 0x83,
    kPcon = 0x87,
    kTcon = 0x88,
    kTmod = 0x89,
    kTl0 = 0x8A,
    kTh1 = 0x8D,
    kP1 = 0x90,
    kScon = 0x98,
    kSbuf = 0x99,
    kP2 = 0xA0,
    kIe = 0xA8,
    kP3 = 0xB0,
    kIp = 0xB8,
    kPsw = 0xD0,
    kAcc = 0xE0,
    kB = 0xF0,
  };
  // Where each timer byte is in timers_: TL0, TL1, TH0, TH1, in the order of their addresses.
  enum TimerByte : std::size_t { kLow0, kLow1, kHigh0, kHigh1 };

  // ---- memory ----
  [[nodiscard]] std::uint8_t code(std::uint16_t address) const {
    return rom_.empty() ? std::uint8_t{0xFF} : rom_[address & rom_mask_];
  }
  std::uint8_t fetch() { return code(program_counter_++); }
  std::uint16_t fetch_word() {
    const int high = fetch();
    return static_cast<std::uint16_t>(high << 8 | fetch());
  }
  [[nodiscard]] std::uint8_t& working(int index) { return ram_[static_cast<std::size_t>((status_ & kBank) + index)]; }
  // @R0 and @R1. This chip has nothing above its 128 bytes.
  [[nodiscard]] std::uint8_t read_indirect(int index) {
    const std::uint8_t address = working(index);
    return address < kRamBytes ? ram_[address] : std::uint8_t{0xFF};
  }
  void write_indirect(int index, std::uint8_t value) {
    const std::uint8_t address = working(index);
    if (address < kRamBytes) {
      ram_[address] = value;
    }
  }
  // `latch`: an instruction that reads, changes and writes a port works on what was last written there, not on its
  // pins.
  [[nodiscard]] std::uint8_t read_direct(std::uint8_t address, bool latch = false) {
    return address < kRamBytes ? ram_[address] : read_special(address, latch);
  }
  void write_direct(std::uint8_t address, std::uint8_t value) {
    if (address < kRamBytes) {
      ram_[address] = value;
    } else {
      write_special(address, value);
    }
  }

  [[nodiscard]] std::uint8_t parity() const {
    std::uint8_t folded = static_cast<std::uint8_t>(accumulator_ ^ (accumulator_ >> 4));
    folded = static_cast<std::uint8_t>(folded ^ (folded >> 2));
    folded = static_cast<std::uint8_t>(folded ^ (folded >> 1));
    return folded & 1;
  }

  [[nodiscard]] std::uint8_t read_special(std::uint8_t address, bool latch) {
    switch (address) {
    case kP0:
      return read_port(0, latch);
    case kP1:
      return read_port(1, latch);
    case kP2:
      return read_port(2, latch);
    case kP3:
      return read_port(3, latch);
    case kSp:
      return stack_pointer_;
    case kDpl:
      return static_cast<std::uint8_t>(data_pointer_);
    case kDph:
      return static_cast<std::uint8_t>(data_pointer_ >> 8);
    case kPcon:
      return power_control_;
    case kTcon:
      return timer_control_;
    case kTmod:
      return timer_mode_;
    case kTl0:
    case kTl0 + 1:
    case kTl0 + 2:
    case kTh1:
      return timers_[static_cast<std::size_t>(address - kTl0)];
    case kScon:
      return serial_control_;
    case kSbuf:
      return receive_buffer_;
    case kIe:
      return interrupt_enable_;
    case kIp:
      return interrupt_priority_;
    case kPsw:
      return psw();
    case kAcc:
      return accumulator_;
    case kB:
      return b_;
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint8_t read_port(int index, bool latch) {
    const std::uint8_t written = port(index);
    return latch ? written : static_cast<std::uint8_t>(link_.port_in(index) & written);
  }
  void write_port(int index, std::uint8_t value) {
    ports_[static_cast<std::size_t>(index)] = value;
    link_.port_out(index, value);
  }

  void write_special(std::uint8_t address, std::uint8_t value) {
    switch (address) {
    case kP0:
      write_port(0, value);
      break;
    case kP1:
      write_port(1, value);
      break;
    case kP2:
      write_port(2, value);
      break;
    case kP3:
      write_port(3, value);
      break;
    case kSp:
      stack_pointer_ = value;
      break;
    case kDpl:
      data_pointer_ = static_cast<std::uint16_t>((data_pointer_ & 0xFF00) | value);
      break;
    case kDph:
      data_pointer_ = static_cast<std::uint16_t>((data_pointer_ & 0x00FF) | value << 8);
      break;
    case kPcon:
      power_control_ = value;
      break;
    case kTcon:
      timer_control_ = value;
      break;
    case kTmod:
      timer_mode_ = value;
      break;
    case kTl0:
    case kTl0 + 1:
    case kTl0 + 2:
    case kTh1:
      timers_[static_cast<std::size_t>(address - kTl0)] = value;
      break;
    case kScon:
      serial_control_ = value;
      break;
    case kSbuf:
      start_sending(value);
      break;
    case kIe:
      interrupt_enable_ = value;
      hold_interrupts_ = true;
      break;
    case kIp:
      interrupt_priority_ = value;
      hold_interrupts_ = true;
      break;
    case kPsw:
      status_ = value & 0xFE;
      break;
    case kAcc:
      accumulator_ = value;
      break;
    case kB:
      b_ = value;
      break;
    default:
      break;
    }
  }

  // ---- bits ----
  // 00-7F are the RAM's bytes 20-2F, and 80-FF the registers whose address can be divided by eight.
  [[nodiscard]] static std::uint8_t byte_of_bit(std::uint8_t bit) {
    return bit < 0x80 ? static_cast<std::uint8_t>(0x20 + (bit >> 3)) : static_cast<std::uint8_t>(bit & 0xF8);
  }
  [[nodiscard]] bool read_bit(std::uint8_t bit, bool latch = false) {
    return (read_direct(byte_of_bit(bit), latch) >> (bit & 7) & 1) != 0;
  }
  void write_bit(std::uint8_t bit, bool value) {
    const std::uint8_t address = byte_of_bit(bit);
    const auto mask = static_cast<std::uint8_t>(1 << (bit & 7));
    const std::uint8_t old = read_direct(address, true);
    write_direct(address, static_cast<std::uint8_t>(value ? old | mask : old & ~mask));
  }

  [[nodiscard]] bool carry() const { return (status_ & kCarry) != 0; }
  void set_carry(bool value) { status_ = static_cast<std::uint8_t>((status_ & ~kCarry) | (value ? kCarry : 0)); }

  // ---- the stack ----
  void push(std::uint8_t value) {
    ++stack_pointer_;
    if (stack_pointer_ < kRamBytes) {
      ram_[stack_pointer_] = value;
    }
  }
  [[nodiscard]] std::uint8_t pop() {
    const std::uint8_t value = stack_pointer_ < kRamBytes ? ram_[stack_pointer_] : std::uint8_t{0xFF};
    --stack_pointer_;
    return value;
  }
  void call(std::uint16_t address) {
    push(static_cast<std::uint8_t>(program_counter_));
    push(static_cast<std::uint8_t>(program_counter_ >> 8));
    program_counter_ = address;
  }
  void return_from_call() {
    const int high = pop();
    program_counter_ = static_cast<std::uint16_t>(high << 8 | pop());
  }

  // ---- interrupts ----
  void sample_pins() {
    const std::uint8_t now = link_.port_in(3);
    const auto fell = static_cast<std::uint8_t>(pins_ & ~now);
    pins_ = now;
    // An interrupt pin set to levels gives its flag the pin's state; one set to edges only ever sets it.
    const auto pin = [&](std::uint8_t mask, std::uint8_t on_edge, std::uint8_t flag) {
      if ((timer_control_ & on_edge) != 0) {
        if ((fell & mask) != 0) {
          timer_control_ |= flag;
        }
      } else {
        const bool low = (now & mask) == 0;
        timer_control_ = static_cast<std::uint8_t>((timer_control_ & ~flag) | (low ? flag : 0));
      }
    };
    pin(kPinInt0, kOnEdge0, kEdge0);
    pin(kPinInt1, kOnEdge1, kEdge1);
    if ((timer_mode_ & kCounter) != 0 && (fell & kPinTimer0) != 0 && timer_runs(0)) {
      count(0);
    }
    if ((timer_mode_ & kCounter << 4) != 0 && (fell & kPinTimer1) != 0 && timer_runs(1)) {
      count(1);
    }
  }

  [[nodiscard]] bool asks(int source) const {
    switch (source) {
    case 0:
      return (timer_control_ & kEdge0) != 0;
    case 1:
      return (timer_control_ & kOverflow0) != 0;
    case 2:
      return (timer_control_ & kEdge1) != 0;
    case 3:
      return (timer_control_ & kOverflow1) != 0;
    default:
      return (serial_control_ & (kSent | kReceived)) != 0;
    }
  }
  [[nodiscard]] int waiting_interrupt() const {
    if ((interrupt_enable_ & kAllInterrupts) == 0 || high_in_service_) {
      return -1;
    }
    for (const bool high : {true, false}) {
      if (!high && low_in_service_) {
        break;
      }
      for (int source = 0; source < 5; ++source) {
        const bool is_high = (interrupt_priority_ >> source & 1) != 0;
        if (is_high == high && (interrupt_enable_ >> source & 1) != 0 && asks(source)) {
          return source;
        }
      }
    }
    return -1;
  }
  void take_interrupt(int source) {
    if ((interrupt_priority_ >> source & 1) != 0) {
      high_in_service_ = true;
    } else {
      low_in_service_ = true;
    }
    power_control_ &= static_cast<std::uint8_t>(~kIdle);
    // The hardware clears the timers' flags, and the pins' if they work by edges; the program clears the serial port's.
    const auto clear = [this](std::uint8_t flag) { timer_control_ &= static_cast<std::uint8_t>(~flag); };
    if (source == 0 && (timer_control_ & kOnEdge0) != 0) {
      clear(kEdge0);
    } else if (source == 1) {
      clear(kOverflow0);
    } else if (source == 2 && (timer_control_ & kOnEdge1) != 0) {
      clear(kEdge1);
    } else if (source == 3) {
      clear(kOverflow1);
    }
    call(static_cast<std::uint16_t>(3 + source * 8));
  }
  void return_from_interrupt() {
    return_from_call();
    if (high_in_service_) {
      high_in_service_ = false;
    } else {
      low_in_service_ = false;
    }
    hold_interrupts_ = true;
  }

  // ---- timers ----
  [[nodiscard]] int mode_of(int timer) const { return timer_mode_ >> (timer * 4) & kModeBits; }
  [[nodiscard]] bool timer_runs(int timer) const {
    const bool on = (timer_control_ & (timer == 0 ? kRun0 : kRun1)) != 0;
    const bool gated = (timer_mode_ >> (timer * 4) & kGate) != 0;
    return on && (!gated || (pins_ & (timer == 0 ? kPinInt0 : kPinInt1)) != 0);
  }

  void run_timers(int cycles) {
    if (send_bits_ != 0 && !sends_by_timer()) {
      send_clocks(cycles * 12);
    }
    const int mode0 = mode_of(0);
    const bool timer0 = (timer_mode_ & kCounter) == 0 && timer_runs(0);
    // With timer 0 in mode 3, timer 1's run bit and flag belong to TH0, and timer 1 always runs, for the baud rate.
    const bool split = mode0 == 3;
    const bool high_half = split && (timer_control_ & kRun1) != 0;
    const bool timer1 = (timer_mode_ & kCounter << 4) == 0 && mode_of(1) != 3 && (split || timer_runs(1));
    if (!timer0 && !timer1 && !high_half) {
      return;
    }
    for (int i = 0; i < cycles; ++i) {
      if (timer0) {
        count(0);
      }
      if (high_half && ++timers_[kHigh0] == 0) {
        timer_control_ |= kOverflow1;
      }
      if (timer1) {
        count(1);
      }
    }
  }

  void count(int timer) {
    const auto low_index = static_cast<std::size_t>(timer);
    std::uint8_t& low = timers_[kLow0 + low_index];
    std::uint8_t& high = timers_[kHigh0 + low_index];
    switch (mode_of(timer)) {
    case 0: // 13 bits
      low = static_cast<std::uint8_t>((low + 1) & 0x1F);
      if (low == 0 && ++high == 0) {
        timer_overflows(timer);
      }
      break;
    case 1: // 16 bits
      if (++low == 0 && ++high == 0) {
        timer_overflows(timer);
      }
      break;
    case 2: // 8 bits, with what is in the high byte loaded again
      if (++low == 0) {
        low = high;
        timer_overflows(timer);
      }
      break;
    default: // timer 0's low half; timer 1 stands still
      if (timer == 0 && ++low == 0) {
        timer_overflows(0);
      }
      break;
    }
  }
  void timer_overflows(int timer) {
    if (timer == 0) {
      timer_control_ |= kOverflow0;
      return;
    }
    if (mode_of(0) != 3) {
      timer_control_ |= kOverflow1;
    }
    if (send_bits_ != 0 && sends_by_timer()) {
      send_clocks(1);
    }
  }

  // ---- the serial port ----
  // SM0 and SM1: 0 shifts eight bits at a twelfth of the clock, 1 and 3 send ten and eleven bits at timer 1's rate, 2
  // eleven at a 64th of the clock.
  [[nodiscard]] int serial_mode() const { return serial_control_ >> 6; }
  [[nodiscard]] bool sends_by_timer() const { return (serial_mode() & 1) != 0; }
  void start_sending(std::uint8_t value) {
    send_buffer_ = value;
    send_ninth_ = (serial_control_ & kSendNinth) != 0;
    const int mode = serial_mode();
    send_bits_ = mode == 0 ? 8 : mode == 1 ? 10 : 11;
    send_time_ = 0;
  }
  // The unit is an overflow of timer 1, or a clock period.
  void send_clocks(int units) {
    const int halved = (power_control_ & kDoubleRate) != 0 ? 2 : 1;
    const int per_bit = serial_mode() == 0 ? 12 : serial_mode() == 2 ? 64 / halved : 32 / halved;
    send_time_ += units;
    while (send_time_ >= per_bit && send_bits_ != 0) {
      send_time_ -= per_bit;
      if (--send_bits_ == 0) {
        serial_control_ |= kSent;
        link_.serial_out(send_buffer_, send_ninth_);
      }
    }
  }

  // ---- arithmetic ----
  void add(std::uint8_t value, bool with_carry) {
    const int extra = with_carry && carry() ? 1 : 0;
    const int sum = accumulator_ + value + extra;
    const bool half = (accumulator_ & 0x0F) + (value & 0x0F) + extra > 0x0F;
    const bool overflow = ((accumulator_ ^ sum) & (value ^ sum) & 0x80) != 0;
    set_arithmetic(sum > 0xFF, half, overflow);
    accumulator_ = static_cast<std::uint8_t>(sum);
  }
  void subtract(std::uint8_t value) {
    const int extra = carry() ? 1 : 0;
    const int difference = accumulator_ - value - extra;
    const bool half = (accumulator_ & 0x0F) - (value & 0x0F) - extra < 0;
    const bool overflow = ((accumulator_ ^ value) & (accumulator_ ^ difference) & 0x80) != 0;
    set_arithmetic(difference < 0, half, overflow);
    accumulator_ = static_cast<std::uint8_t>(difference);
  }
  void set_arithmetic(bool new_carry, bool half, bool overflow) {
    status_ = static_cast<std::uint8_t>((status_ & ~(kCarry | kAuxiliary | kOverflow)) | (new_carry ? kCarry : 0) |
                                        (half ? kAuxiliary : 0) | (overflow ? kOverflow : 0));
  }
  void decimal_adjust() {
    int value = accumulator_;
    bool new_carry = carry();
    if ((value & 0x0F) > 9 || (status_ & kAuxiliary) != 0) {
      value += 0x06;
    }
    new_carry = new_carry || value > 0xFF;
    if (((value >> 4) & 0x0F) > 9 || new_carry) {
      value += 0x60;
    }
    set_carry(new_carry || value > 0xFF); // it is never cleared
    accumulator_ = static_cast<std::uint8_t>(value);
  }
  void multiply() {
    const int product = accumulator_ * b_;
    accumulator_ = static_cast<std::uint8_t>(product);
    b_ = static_cast<std::uint8_t>(product >> 8);
    status_ = static_cast<std::uint8_t>((status_ & ~(kCarry | kOverflow)) | (product > 0xFF ? kOverflow : 0));
  }
  void divide() {
    status_ &= static_cast<std::uint8_t>(~(kCarry | kOverflow));
    if (b_ == 0) {
      status_ |= kOverflow;
      return;
    }
    const auto quotient = static_cast<std::uint8_t>(accumulator_ / b_);
    b_ = static_cast<std::uint8_t>(accumulator_ % b_);
    accumulator_ = quotient;
  }

  // ---- instructions ----
  void jump_if(bool condition) {
    const auto offset = static_cast<std::int8_t>(fetch());
    if (condition) {
      program_counter_ = static_cast<std::uint16_t>(program_counter_ + offset);
    }
  }
  void compare_and_jump(std::uint8_t left, std::uint8_t right) {
    set_carry(left < right);
    jump_if(left != right);
  }

  // The operand in the low half of most opcodes: 4 immediate, 5 direct, 6 and 7 through R0 and R1, 8 to F a register.
  [[nodiscard]] std::uint8_t read_operand(int opcode) {
    const int low = opcode & 0x0F;
    if (low == 4) {
      return fetch();
    }
    if (low == 5) {
      return read_direct(fetch());
    }
    return low < 8 ? read_indirect(low & 1) : working(low & 7);
  }
  void write_operand(int opcode, std::uint8_t value) {
    const int low = opcode & 0x0F;
    if (low < 8) {
      write_indirect(low & 1, value);
    } else {
      working(low & 7) = value;
    }
  }

  // ORL, ANL and XRL to a direct address.
  template <class Operation>
  int change_direct(bool immediate, Operation operation) {
    const std::uint8_t address = fetch();
    const std::uint8_t value = immediate ? fetch() : accumulator_;
    write_direct(address, static_cast<std::uint8_t>(operation(read_direct(address, true), value)));
    return immediate ? 2 : 1;
  }

  // AJMP and ACALL stay in the 2K of the next instruction.
  int short_jump(int opcode) {
    const int low = fetch();
    const auto target = static_cast<std::uint16_t>((program_counter_ & 0xF800) | (opcode & 0xE0) << 3 | low);
    if ((opcode & 0x10) != 0) {
      call(target);
    } else {
      program_counter_ = target;
    }
    return 2;
  }

  int execute(int opcode) {
    if ((opcode & 0x1F) == 0x01 || (opcode & 0x1F) == 0x11) {
      return short_jump(opcode);
    }
    return (opcode & 0x0F) < 4 ? execute_special(opcode) : execute_regular(opcode);
  }

  // The first four columns of the opcode table.
  int execute_special(int opcode) {
    switch (opcode) {
    case 0x00:
      return 1; // NOP
    case 0x02:
      program_counter_ = fetch_word();
      return 2; // LJMP
    case 0x12:
      call_long();
      return 2; // LCALL
    case 0x22:
      return_from_call();
      return 2; // RET
    case 0x32:
      return_from_interrupt();
      return 2; // RETI
    case 0x03:
      accumulator_ = static_cast<std::uint8_t>(accumulator_ >> 1 | accumulator_ << 7);
      return 1; // RR A
    case 0x23:
      accumulator_ = static_cast<std::uint8_t>(accumulator_ << 1 | accumulator_ >> 7);
      return 1;  // RL A
    case 0x13: { // RRC A
      const bool out = (accumulator_ & 1) != 0;
      accumulator_ = static_cast<std::uint8_t>(accumulator_ >> 1 | (carry() ? 0x80 : 0));
      set_carry(out);
      return 1;
    }
    case 0x33: { // RLC A
      const bool out = (accumulator_ & 0x80) != 0;
      accumulator_ = static_cast<std::uint8_t>(accumulator_ << 1 | (carry() ? 1 : 0));
      set_carry(out);
      return 1;
    }
    case 0x10: { // JBC bit,rel
      const std::uint8_t bit = fetch();
      const bool set = read_bit(bit, true);
      if (set) {
        write_bit(bit, false);
      }
      jump_if(set);
      return 2;
    }
    case 0x20:   // JB bit,rel
    case 0x30: { // JNB bit,rel
      const bool set = read_bit(fetch());
      jump_if(set == (opcode == 0x20));
      return 2;
    }
    case 0x40:
      jump_if(carry());
      return 2; // JC
    case 0x50:
      jump_if(!carry());
      return 2; // JNC
    case 0x60:
      jump_if(accumulator_ == 0);
      return 2; // JZ
    case 0x70:
      jump_if(accumulator_ != 0);
      return 2; // JNZ
    case 0x80:
      jump_if(true);
      return 2; // SJMP
    case 0x42:
      return change_direct(false, [](int left, int right) { return left | right; }); // ORL direct,A
    case 0x43:
      return change_direct(true, [](int left, int right) { return left | right; });
    case 0x52:
      return change_direct(false, [](int left, int right) { return left & right; }); // ANL
    case 0x53:
      return change_direct(true, [](int left, int right) { return left & right; });
    case 0x62:
      return change_direct(false, [](int left, int right) { return left ^ right; }); // XRL
    case 0x63:
      return change_direct(true, [](int left, int right) { return left ^ right; });
    case 0x72: { // ORL C,bit
      const bool bit = read_bit(fetch());
      set_carry(carry() || bit);
      return 2;
    }
    case 0xA0: { // ORL C,/bit
      const bool bit = read_bit(fetch());
      set_carry(carry() || !bit);
      return 2;
    }
    case 0x82: { // ANL C,bit
      const bool bit = read_bit(fetch());
      set_carry(carry() && bit);
      return 2;
    }
    case 0xB0: { // ANL C,/bit
      const bool bit = read_bit(fetch());
      set_carry(carry() && !bit);
      return 2;
    }
    case 0x92:
      write_bit(fetch(), carry());
      return 2; // MOV bit,C
    case 0xA2:
      set_carry(read_bit(fetch()));
      return 1;  // MOV C,bit
    case 0xB2: { // CPL bit
      const std::uint8_t bit = fetch();
      write_bit(bit, !read_bit(bit, true));
      return 1;
    }
    case 0xB3:
      set_carry(!carry());
      return 1; // CPL C
    case 0xC2:
      write_bit(fetch(), false);
      return 1; // CLR bit
    case 0xD2:
      write_bit(fetch(), true);
      return 1; // SETB bit
    case 0xC3:
      set_carry(false);
      return 1; // CLR C
    case 0xD3:
      set_carry(true);
      return 1; // SETB C
    case 0x73:
      program_counter_ = static_cast<std::uint16_t>(data_pointer_ + accumulator_);
      return 2; // JMP @A+DPTR
    case 0x83:
      accumulator_ = code(static_cast<std::uint16_t>(program_counter_ + accumulator_));
      return 2; // MOVC @A+PC
    case 0x93:
      accumulator_ = code(static_cast<std::uint16_t>(data_pointer_ + accumulator_));
      return 2; // MOVC @A+DPTR
    case 0x90:
      data_pointer_ = fetch_word();
      return 2; // MOV DPTR,#
    case 0xA3:
      ++data_pointer_;
      return 2; // INC DPTR
    case 0xC0:
      push(read_direct(fetch()));
      return 2;  // PUSH
    case 0xD0: { // POP
      const std::uint8_t address = fetch();
      write_direct(address, pop());
      return 2;
    }
    case 0xE0:
      accumulator_ = link_.external_read(data_pointer_);
      return 2; // MOVX A,@DPTR
    case 0xF0:
      link_.external_write(data_pointer_, accumulator_);
      return 2; // MOVX @DPTR,A
    case 0xE2:
    case 0xE3:
      accumulator_ = link_.external_read(paged_address(opcode & 1));
      return 2; // MOVX A,@Ri
    case 0xF2:
    case 0xF3:
      link_.external_write(paged_address(opcode & 1), accumulator_);
      return 2; // MOVX @Ri,A
    default:
      return 1;
    }
  }
  void call_long() {
    const std::uint16_t target = fetch_word();
    call(target);
  }
  [[nodiscard]] std::uint16_t paged_address(int index) {
    return static_cast<std::uint16_t>(ports_[2] << 8 | working(index));
  }

  // Columns 4 to F: one instruction a row, on A, a direct address, memory or a register.
  int execute_regular(int opcode) {
    const int column = opcode & 0x0F;
    switch (opcode >> 4) {
    case 0x0:   // INC
    case 0x1: { // DEC
      const int change = opcode < 0x10 ? 1 : -1;
      if (column == 4) {
        accumulator_ = static_cast<std::uint8_t>(accumulator_ + change);
      } else if (column == 5) {
        const std::uint8_t address = fetch();
        write_direct(address, static_cast<std::uint8_t>(read_direct(address, true) + change));
      } else {
        write_operand(opcode, static_cast<std::uint8_t>(read_operand(opcode) + change));
      }
      return 1;
    }
    case 0x2:
      add(read_operand(opcode), false);
      return 1; // ADD
    case 0x3:
      add(read_operand(opcode), true);
      return 1; // ADDC
    case 0x4:
      accumulator_ = static_cast<std::uint8_t>(accumulator_ | read_operand(opcode));
      return 1; // ORL
    case 0x5:
      accumulator_ = static_cast<std::uint8_t>(accumulator_ & read_operand(opcode));
      return 1; // ANL
    case 0x6:
      accumulator_ = static_cast<std::uint8_t>(accumulator_ ^ read_operand(opcode));
      return 1; // XRL
    case 0x7:   // MOV ...,#
      if (column == 4) {
        accumulator_ = fetch();
        return 1;
      }
      if (column == 5) {
        const std::uint8_t address = fetch();
        write_direct(address, fetch());
        return 2;
      }
      write_operand(opcode, fetch());
      return 1;
    case 0x8: { // DIV AB, and MOV direct,...
      if (column == 4) {
        divide();
        return 4;
      }
      const std::uint8_t value = read_operand(opcode); // the source's address comes first
      write_direct(fetch(), value);
      return 2;
    }
    case 0x9:
      subtract(read_operand(opcode));
      return 1; // SUBB
    case 0xA:   // MUL AB, and MOV ...,direct
      if (column == 4) {
        multiply();
        return 4;
      }
      if (column == 5) {
        return 1; // A5 isn't used
      }
      write_operand(opcode, read_direct(fetch()));
      return 2;
    case 0xB: { // CJNE
      if (column == 4) {
        const std::uint8_t value = fetch();
        compare_and_jump(accumulator_, value);
      } else if (column == 5) {
        const std::uint8_t value = read_direct(fetch());
        compare_and_jump(accumulator_, value);
      } else {
        const std::uint8_t left = read_operand(opcode);
        const std::uint8_t right = fetch();
        compare_and_jump(left, right);
      }
      return 2;
    }
    case 0xC: { // SWAP, and XCH
      if (column == 4) {
        accumulator_ = static_cast<std::uint8_t>(accumulator_ << 4 | accumulator_ >> 4);
        return 1;
      }
      const std::uint8_t old = accumulator_;
      if (column == 5) {
        const std::uint8_t address = fetch();
        accumulator_ = read_direct(address, true);
        write_direct(address, old);
      } else {
        accumulator_ = read_operand(opcode);
        write_operand(opcode, old);
      }
      return 1;
    }
    case 0xD: // DA, DJNZ and XCHD
      if (column == 4) {
        decimal_adjust();
        return 1;
      }
      if (column == 6 || column == 7) {
        const std::uint8_t value = read_operand(opcode);
        write_operand(opcode, static_cast<std::uint8_t>((value & 0xF0) | (accumulator_ & 0x0F)));
        accumulator_ = static_cast<std::uint8_t>((accumulator_ & 0xF0) | (value & 0x0F));
        return 1;
      }
      if (column == 5) {
        const std::uint8_t address = fetch();
        const auto left = static_cast<std::uint8_t>(read_direct(address, true) - 1);
        write_direct(address, left);
        jump_if(left != 0);
      } else {
        const auto left = static_cast<std::uint8_t>(working(column & 7) - 1);
        working(column & 7) = left;
        jump_if(left != 0);
      }
      return 2;
    case 0xE: // CLR A, and MOV A,...
      accumulator_ = column == 4 ? std::uint8_t{0} : read_operand(opcode);
      return 1;
    default: // CPL A, and MOV ...,A
      if (column == 4) {
        accumulator_ = static_cast<std::uint8_t>(~accumulator_);
      } else if (column == 5) {
        write_direct(fetch(), accumulator_);
      } else {
        write_operand(opcode, accumulator_);
      }
      return 1;
    }
  }

  Link link_;
  std::span<const std::uint8_t> rom_;
  std::uint16_t rom_mask_ = 0;
  std::array<std::uint8_t, kRamBytes> ram_{};
  std::uint16_t program_counter_ = 0;
  std::uint16_t data_pointer_ = 0;
  std::uint8_t accumulator_ = 0;
  std::uint8_t b_ = 0;
  std::uint8_t status_ = 0; // PSW without the parity
  std::uint8_t stack_pointer_ = 7;
  std::array<std::uint8_t, 4> ports_{0xFF, 0xFF, 0xFF, 0xFF};
  std::uint8_t interrupt_priority_ = 0;
  std::uint8_t interrupt_enable_ = 0;
  std::uint8_t timer_mode_ = 0;
  std::uint8_t timer_control_ = 0;
  std::array<std::uint8_t, 4> timers_{};
  std::uint8_t serial_control_ = 0;
  std::uint8_t power_control_ = 0;
  std::uint8_t receive_buffer_ = 0;
  std::uint8_t send_buffer_ = 0;
  bool send_ninth_ = false;
  int send_bits_ = 0;
  int send_time_ = 0;
  std::uint8_t pins_ = 0xFF; // P3 at the last look
  bool low_in_service_ = false;
  bool high_in_service_ = false;
  bool hold_interrupts_ = false; // one more instruction runs after a RETI, or a write to IE or IP
};

} // namespace vitrine::devices
