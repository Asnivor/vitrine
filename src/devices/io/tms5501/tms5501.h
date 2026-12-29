// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/tms5501.cpp, tms5501.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A template over its machine, driven by the times of its events instead of MAME's timers and serial interface;
//   the receiver samples the middle of each bit; a change of the clock test bit changes the bit rate at once; input
//   7 interrupts.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Texas Instruments' TMS5501 multifunction input/output controller for the 8080: a serial port, eight inputs, eight
// outputs, five interval timers, and an interrupt controller that puts the RST instructions on the bus.
//
// Times are in the chip's own clock. Host is the machine:
//
//   void serial_output(bool level, std::int64_t now);  // the transmitter's pin, at the start of each bit
//   std::uint8_t external_inputs();                    // XI0 to XI7
//   void external_outputs(std::uint8_t value);         // XO0 to XO7
template <class Host>
class Tms5501 {
public:
  Tms5501(Host& host, int clock_hz) : host_(host), clock_hz_(clock_hz) {}

  void power_on(std::int64_t now) {
    mask_ = 0;
    rate_ = 0;
    sense_ = false;
    receive_buffer_ = 0;
    now_ = now;
    command_ = 0;
    reset_all();
    host_.external_outputs(0);
  }

  // ---- the CPU's side: registers 0 to 15 ----
  [[nodiscard]] std::uint8_t read(int reg, std::int64_t now) {
    run_to(now);
    switch (reg & 0x0F) {
    case 0:
      receive_full_ = false;
      pending_ &= static_cast<std::uint8_t>(~kReceived);
      return receive_buffer_;
    case 1:
      return host_.external_inputs();
    case 2:
      return acknowledge();
    case 3: {
      const std::uint8_t value = status();
      overrun_ = false;
      return value;
    }
    default:
      return 0xFF;
    }
  }

  void write(int reg, std::uint8_t value, std::int64_t now) {
    run_to(now);
    reg &= 0x0F;
    switch (reg) {
    case 4:
      write_command(value);
      break;
    case 5:
      rate_ = value;
      break;
    case 6:
      transmit_buffer_ = value;
      if (transmit_bit_ < 0) {
        begin_transmit(now);
      } else {
        transmit_full_ = true;
      }
      break;
    case 7:
      host_.external_outputs(value);
      break;
    case 8:
      mask_ = value;
      break;
    default:
      if (reg >= kFirstTimer && reg < kFirstTimer + static_cast<int>(kTimers)) {
        timer_due_[static_cast<std::size_t>(reg - kFirstTimer)] = now + std::int64_t{value} * kTimerClocks;
        plan();
        run_to(now); // a timer loaded with nothing interrupts at once
      }
      break;
    }
  }

  // ---- interrupts ----
  [[nodiscard]] bool interrupt() const { return (command_ & kEnableAcknowledge) != 0 && (pending_ & mask_) != 0; }
  // The instruction the chip answers the CPU's acknowledge with, without answering.
  [[nodiscard]] std::uint8_t vector() const {
    for (int level = 0; level < 8; ++level) {
      if ((((pending_ & mask_) >> level) & 1) != 0) {
        return static_cast<std::uint8_t>(0xC7 | (level << 3));
      }
    }
    return 0;
  }
  std::uint8_t acknowledge() {
    const std::uint8_t instruction = vector();
    if (instruction != 0) {
      pending_ &= static_cast<std::uint8_t>(~(1 << ((instruction >> 3) & 7)));
    }
    return instruction;
  }

  // ---- the pins ----
  // The sensor input, whose rising edge interrupts.
  void set_sense(bool level) {
    if (level && !sense_) {
      pending_ |= kSensed;
    }
    sense_ = level;
  }
  // Input 7, whose rising edge interrupts in timer 5's place when a command asks for it.
  void set_input7(bool level) {
    if (level && !input7_ && (command_ & kInput7Interrupts) != 0) {
      pending_ |= kTimerInterrupts.back();
    }
    input7_ = level;
  }
  // The receiver's pin changes at `now`.
  void serial_input(bool level, std::int64_t now) {
    run_to(now);
    if (receive_line_ && !level && receive_bit_ < 0 && (command_ & kBreak) == 0 && bit_clocks() != 0) {
      receive_bit_ = 0;
      receive_due_ = now + bit_clocks() / 2;
      plan();
    }
    receive_line_ = level;
  }

  void run_to(std::int64_t now) {
    while (next_event_ <= now) {
      now_ = next_event_;
      for (std::size_t timer = 0; timer < kTimers; ++timer) {
        if (timer_due_[timer] == now_) {
          timer_due_[timer] = kNever;
          timer_expired(timer);
        }
      }
      if (transmit_due_ == now_) {
        next_transmit_bit();
      }
      if (receive_due_ == now_) {
        sample_receiver();
      }
      plan();
    }
    now_ = now;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("TMS5501", 1, [&] {
      archive.sync("now", now_);
      archive.sync("command", command_);
      archive.sync("rate", rate_);
      archive.sync("mask", mask_);
      archive.sync("pending", pending_);
      archive.sync("sense", sense_);
      archive.sync("input7", input7_);
      archive.sync_array("timers", std::span(timer_due_));
      archive.sync("transmit_buffer", transmit_buffer_);
      archive.sync("transmit_full", transmit_full_);
      archive.sync("transmit_shift", transmit_shift_);
      archive.sync("transmit_bit", transmit_bit_);
      archive.sync("transmit_due", transmit_due_);
      archive.sync("receive_line", receive_line_);
      archive.sync("receive_buffer", receive_buffer_);
      archive.sync("receive_full", receive_full_);
      archive.sync("receive_shift", receive_shift_);
      archive.sync("receive_bit", receive_bit_);
      archive.sync("receive_due", receive_due_);
      archive.sync("overrun", overrun_);
      archive.sync("framing_error", framing_error_);
      plan();
    });
  }

private:
  static constexpr std::size_t kTimers = 5;
  static constexpr int kFirstTimer = 9;
  static constexpr std::int64_t kTimerClocks = 128;
  static constexpr std::int64_t kNever = INT64_MAX;

  // Interrupts, the highest priority first.
  static constexpr std::uint8_t kSensed = 0x04;
  static constexpr std::uint8_t kReceived = 0x10;
  static constexpr std::uint8_t kTransmitted = 0x20;
  static constexpr std::array<std::uint8_t, kTimers> kTimerInterrupts = {0x01, 0x02, 0x08, 0x40, 0x80};

  // The command register.
  static constexpr std::uint8_t kReset = 0x01;
  static constexpr std::uint8_t kBreak = 0x02;
  static constexpr std::uint8_t kInput7Interrupts = 0x04; // instead of timer 5
  static constexpr std::uint8_t kEnableAcknowledge = 0x08;
  static constexpr std::uint8_t kFastClock = 0x10; // the serial port at eight times its rate

  static constexpr std::uint8_t kOneStopBit = 0x80; // the rate register
  static constexpr int kDataBits = 8;

  [[nodiscard]] std::uint8_t status() const {
    const bool receiving = receive_bit_ >= 0;
    return static_cast<std::uint8_t>((framing_error_ ? 0x01 : 0) | (overrun_ ? 0x02 : 0) | (receiving ? 0 : 0x04) |
                                     (receive_full_ ? 0x08 : 0) | (transmit_full_ ? 0 : 0x10) |
                                     ((pending_ & mask_) != 0 ? 0x20 : 0) | (receive_bit_ > 0 ? 0x40 : 0) |
                                     (receiving ? 0x80 : 0));
  }

  void write_command(std::uint8_t value) {
    const std::uint8_t before = command_;
    command_ = value;
    if ((value & kReset) != 0) {
      reset_all();
    } else if ((value & kBreak) != 0) {
      stop_serial();
      host_.serial_output(false, now_);
    } else if ((before & kBreak) != 0) {
      host_.serial_output(true, now_);
    }
  }

  void stop_serial() {
    transmit_bit_ = -1;
    transmit_full_ = false;
    transmit_due_ = kNever;
    receive_bit_ = -1;
    receive_due_ = kNever;
    plan();
  }
  void reset_all() {
    receive_full_ = false;
    overrun_ = false;
    framing_error_ = false;
    timer_due_.fill(kNever);
    pending_ = kTransmitted;
    stop_serial();
    host_.serial_output(true, now_);
  }

  void timer_expired(std::size_t timer) {
    if (timer != kTimers - 1 || (command_ & kInput7Interrupts) == 0) {
      pending_ |= kTimerInterrupts[timer];
    }
  }

  // The clocks a serial bit takes, or 0 while no rate is chosen; of several, the fastest is used.
  [[nodiscard]] std::int64_t bit_clocks() const {
    constexpr std::array<int, 7> kRates = {110, 150, 300, 1200, 2400, 4800, 9600};
    for (std::size_t index = kRates.size(); index-- > 0;) {
      if (((rate_ >> index) & 1) != 0) {
        return clock_hz_ / (std::int64_t{kRates[index]} * ((command_ & kFastClock) != 0 ? 8 : 1));
      }
    }
    return 0;
  }

  // ---- the transmitter ----
  void begin_transmit(std::int64_t now) {
    pending_ |= kTransmitted;
    transmit_full_ = false;
    if (bit_clocks() == 0) {
      return;
    }
    transmit_shift_ = transmit_buffer_;
    transmit_bit_ = 0;
    transmit_due_ = now + bit_clocks();
    host_.serial_output(false, now);
    plan();
  }
  // Bit 0 is the start bit, 1 to 8 the byte, then the stop bits.
  void next_transmit_bit() {
    const int stop_bits = (rate_ & kOneStopBit) != 0 ? 1 : 2;
    if (++transmit_bit_ > kDataBits + stop_bits) {
      transmit_bit_ = -1;
      transmit_due_ = kNever;
      if (transmit_full_) {
        begin_transmit(now_);
      }
      return;
    }
    host_.serial_output(transmit_bit_ > kDataBits || ((transmit_shift_ >> (transmit_bit_ - 1)) & 1) != 0, now_);
    transmit_due_ = now_ + std::max<std::int64_t>(bit_clocks(), 1);
  }

  // ---- the receiver ----
  void sample_receiver() {
    if (receive_bit_ == 0) {
      if (receive_line_) { // no start bit after all
        receive_bit_ = -1;
        receive_due_ = kNever;
        return;
      }
      receive_shift_ = 0;
    } else if (receive_bit_ <= kDataBits) {
      receive_shift_ = static_cast<std::uint8_t>((receive_shift_ >> 1) | (receive_line_ ? 0x80 : 0));
    } else {
      framing_error_ = !receive_line_;
      overrun_ = overrun_ || receive_full_;
      receive_buffer_ = receive_shift_;
      receive_full_ = true;
      pending_ |= kReceived;
      receive_bit_ = -1;
      receive_due_ = kNever;
      return;
    }
    ++receive_bit_;
    receive_due_ = now_ + std::max<std::int64_t>(bit_clocks(), 1);
  }

  void plan() {
    next_event_ = std::min(transmit_due_, receive_due_);
    for (const std::int64_t due : timer_due_) {
      next_event_ = std::min(next_event_, due);
    }
  }

  Host& host_;
  const int clock_hz_;
  std::int64_t now_ = 0;
  std::int64_t next_event_ = kNever;

  std::uint8_t command_ = 0;
  std::uint8_t rate_ = 0;
  std::uint8_t mask_ = 0;
  std::uint8_t pending_ = 0;
  bool sense_ = false;
  bool input7_ = false;
  std::array<std::int64_t, kTimers> timer_due_ = [] {
    std::array<std::int64_t, kTimers> none{};
    none.fill(kNever);
    return none;
  }();

  std::uint8_t transmit_buffer_ = 0;
  bool transmit_full_ = false;
  std::uint8_t transmit_shift_ = 0;
  int transmit_bit_ = -1; // the bit on the pin; -1: idle
  std::int64_t transmit_due_ = kNever;

  bool receive_line_ = true;
  std::uint8_t receive_buffer_ = 0;
  bool receive_full_ = false;
  std::uint8_t receive_shift_ = 0;
  int receive_bit_ = -1; // the bit awaited; -1: idle
  std::int64_t receive_due_ = kNever;
  bool overrun_ = false;
  bool framing_error_ = false;
};

} // namespace vitrine::devices
