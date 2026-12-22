// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <climits>
#include <cstdint>

namespace vitrine::devices {

// Motorola MC68901 multi-function peripheral. The ST clocks the timer prescalers
// at 2.4576 MHz and drives TBI from display enable. Register numbers are RS1..5
// as in the Motorola MC68901 data sheet, without the 68000's byte lane.
class Mc68901 {
public:
  enum Register {
    kGpip,
    kAer,
    kDdr,
    kIera,
    kIerb,
    kIpra,
    kIprb,
    kIsra,
    kIsrb,
    kImra,
    kImrb,
    kVr,
    kTacr,
    kTbcr,
    kTcdcr,
    kTadr,
    kTbdr,
    kTcdr,
    kTddr,
    kScr,
    kUcr,
    kRsr,
    kTsr,
    kUdr
  };

  Mc68901();
  void clock(int ticks);
  // Ticks until a timer in a delay mode next counts down to zero, or INT_MAX: how far a machine may let time run before
  // it calls clock().
  int next_timer_event() const;
  void use_timer_d_for_serial(bool connected) { serial_timer_ = connected ? 3 : -1; }
  // The X68000 connects TBO instead.
  void use_timer_b_for_serial(bool connected) { serial_timer_ = connected ? 1 : -1; }
  void serial_clock(bool input);
  bool serial_output() const { return output_; }
  void set_inputs(std::uint8_t levels);
  void set_timer_input(int timer, bool high);
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  bool irq() const { return source() >= 0; }
  int acknowledge();
  void receive(std::uint8_t data);
  // RR, active when the receiver is on and its buffer is empty.
  bool receiver_ready() const { return (registers_[kRsr] & 0x81) == 0x01; }
  // The last character to start leaving the transmitter, once, or -1: for a machine whose other end of the line takes
  // whole characters.
  int take_transmitted();
  void sync_state(emu::StateArchive& archive);

private:
  int source() const;
  void request(int channel);
  void count(int timer, int pulses);
  int mode(int timer) const;
  bool active(int timer) const;
  void transmit_clock(int divisor);
  void receive_clock(bool input, int divisor);
  int word_bits() const;
  bool parity(std::uint8_t data) const;

  std::array<std::uint8_t, 24> registers_{};
  std::array<std::uint8_t, 4> counters_{};
  std::array<int, 4> phases_{};
  std::uint8_t inputs_ = 0xff;
  std::uint8_t timer_inputs_ = 0;
  int serial_timer_ = -1; // wiring, not state
  int transmitted_ = -1;
  bool timer_d_high_ = false;
  bool output_ = true;
  std::uint8_t transmit_buffer_ = 0;
  std::uint16_t transmit_shift_ = 0;
  int transmit_bits_ = 0;
  int transmit_ticks_ = 0;
  std::uint8_t receive_shift_ = 0;
  int receive_bits_ = -1;
  int receive_ticks_ = 0;
  std::uint8_t errors_ = 0;
};
} // namespace vitrine::devices
