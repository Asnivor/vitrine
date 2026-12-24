// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Motorola's MC6840 programmable timer: three counters of 16 bits, or two of 8, each with a clock, a gate and an
// output. Vitrine's own, from Motorola's data sheet.
//
// The timers count down in the continuous and the single-shot modes. In the two modes that measure an outside signal
// they only run on.
class Mc6840 {
public:
  static constexpr int kTimers = 3;

  void reset();
  // Counts cycles of the enable clock.
  void advance(int cycles);
  // A falling edge on a timer's own clock input, which counts for one that isn't on the enable clock.
  void clock_input(int timer);

  // Eight registers. A read of the status or a counter can clear an interrupt.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  // Timers from 0. A high gate stops one.
  void set_gate(int timer, bool high) { at(timer).gate = high; }
  // Timer 2's output is wired to timer 1's clock.
  void chain_first_to_second(bool on) { chained_ = on; }

  [[nodiscard]] bool output(int timer) const;
  // How often an output has changed since the last call.
  int take_changes(int timer);
  [[nodiscard]] bool interrupt() const;

  void sync_state(emu::StateArchive& archive);

private:
  struct Timer {
    std::uint8_t control = 0;
    std::uint16_t latch = 0xFFFF;
    std::uint16_t count = 0xFFFF;
    bool level = false;
    bool flag = false;
    bool gate = false;
    bool finished = false;     // a single shot has been given
    std::uint32_t changes = 0; // (it may go round)
  };

  // The control registers' bits.
  static constexpr std::uint8_t kInternalClock = 0x02;
  static constexpr std::uint8_t kEightBits = 0x04;
  static constexpr std::uint8_t kMeasure = 0x08;
  static constexpr std::uint8_t kNoStartOnWrite = 0x10;
  static constexpr std::uint8_t kSingleShot = 0x20;
  static constexpr std::uint8_t kInterrupt = 0x40;
  static constexpr std::uint8_t kOutput = 0x80;

  [[nodiscard]] Timer& at(int timer) { return timers_[static_cast<std::size_t>(timer)]; }
  [[nodiscard]] const Timer& at(int timer) const { return timers_[static_cast<std::size_t>(timer)]; }
  [[nodiscard]] bool held() const { return (timers_[0].control & 1) != 0; }
  [[nodiscard]] std::uint8_t status() const;
  static void start(Timer& timer);
  void set_level(int timer, bool level);
  void count(int timer, std::int64_t clocks);
  void run_out(int timer);

  std::array<Timer, kTimers> timers_{};
  std::uint8_t high_ = 0; // the byte that goes with the next one, either way
  std::uint8_t low_ = 0;
  std::uint8_t seen_ = 0; // the flags in the last status read
  int prescaler_ = 0;
  bool chained_ = false;
};

} // namespace vitrine::devices
