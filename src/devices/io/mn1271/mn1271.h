// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Matsushita's MN1271, the I/O chip of the National JR-200: four parallel ports, three lines that can interrupt, a
// serial transmitter, four timers of 8 bits and two of 16, three of which make its sound.
//
// The machine sets the pins with set_port(), set_interrupt_input() and calls run(); nothing changes by itself for the
// next cycles_to_event() cycles, so a machine that runs the chip that far at a time sees every change of its outputs.
class Mn1271 {
public:
  enum Port : std::uint8_t { kPortA, kPortB, kPortC, kPortD, kPortCount };
  enum Timer : std::uint8_t { kTimerA, kTimerB, kTimerC, kTimerD, kTimerE, kTimerF, kTimerCount };
  static constexpr std::size_t kInterruptInputs = 3;

  void reset();

  // The 32 registers.
  [[nodiscard]] std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const; // without reading's effects
  void write(int reg, std::uint8_t value);

  void run(int cycles);
  [[nodiscard]] int cycles_to_event() const;

  // The level on a port's pins where they are inputs.
  void set_port(Port port, std::uint8_t pins) { ports_[port].pins = pins; }
  // What is on them: the outputs with the inputs.
  [[nodiscard]] std::uint8_t port(Port port) const {
    const ParallelPort& of = ports_[port];
    return static_cast<std::uint8_t>((of.output & of.direction) | (of.pins & ~of.direction));
  }
  void set_interrupt_input(std::size_t line, bool level);

  [[nodiscard]] bool irq() const {
    return (edges_ & edge_enables_) != 0 || (timer_flags() & timer_enables_) != 0;
  }
  [[nodiscard]] bool serial_out() const { return serial_out_; }
  // A timer's square wave, which changes at each of its underflows.
  [[nodiscard]] bool wave(Timer timer) const { return timers_[timer].wave; }

  void sync_state(emu::StateArchive& archive);

private:
  struct ParallelPort {
    std::uint8_t direction = 0; // a set bit is an output
    std::uint8_t output = 0;
    std::uint8_t pins = 0xFF;
  };
  struct TimerState {
    std::uint8_t control = 0;
    std::uint16_t reload = 0;
    std::uint16_t count = 0;
    int prescaler = 0; // cycles since the last count
    bool flag = false; // it underflowed
    bool wave = false;
  };

  [[nodiscard]] static int timer_of(int reg);
  [[nodiscard]] static int divider(int timer, std::uint8_t control);
  [[nodiscard]] static bool running(int timer, std::uint8_t control);
  [[nodiscard]] std::uint8_t timer_flags() const;
  [[nodiscard]] std::uint8_t serial_status() const;
  void write_timer(int timer, int offset, std::uint8_t value);
  void run_timer(int timer, int cycles);
  void clock_serial();

  std::array<ParallelPort, kPortCount> ports_{};
  std::array<TimerState, kTimerCount> timers_{};

  std::uint8_t interrupt_mode_ = 0; // PIMDR
  std::uint8_t interrupt_output_ = 0;
  std::array<bool, kInterruptInputs> interrupt_inputs_{true, true, true};
  std::uint8_t edges_ = 0;
  std::uint8_t edge_enables_ = 0;
  std::uint8_t timer_enables_ = 0;

  std::uint8_t serial_mode_ = 0;
  std::uint8_t serial_control_ = 0;
  std::uint8_t serial_data_ = 0;
  std::uint8_t shift_register_ = 0;
  int bits_left_ = 0;
  bool data_waiting_ = false;
  bool half_bit_ = false; // the shift clock is timer A's wave
  bool serial_out_ = true;
};

} // namespace vitrine::devices
