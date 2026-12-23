// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The interval timer inside the 1801VM1: a 16-bit down counter with its reload register (177706), its count (177710)
// and its control register (177712). It runs from the processor's clock divided by 128, with two more dividers that
// the program can switch in. Nothing in the VM1A answers its interrupt request, so a program watches the FL bit.
//
// Behaviour from the published description of the chip, "1801VM1" (github.com/1801BM1/cpu11), chapter "Timer".
class K1801Vm1Timer {
public:
  enum Control : std::uint8_t {
    kExternalClock = 0x01, // SP: count pulses on the chip's SP pin
    kCapture = 0x02,       // CAP: never reload, run through zero
    kMonitor = 0x04,       // MON: note the count reaching zero
    kOneShot = 0x08,       // OS: stop at zero
    kRun = 0x10,           // RUN
    kDivideBy16 = 0x20,    // D16
    kDivideBy4 = 0x40,     // D4
    kElapsed = 0x80,       // FL: zero was reached, set by the chip
  };

  void power_on();
  // INIT stops the timer; the counts keep what they hold.
  void bus_reset(std::int64_t clock);

  // `clock` is the processor's clock count at the access.
  [[nodiscard]] std::uint16_t limit() const { return limit_; }
  [[nodiscard]] std::uint16_t count(std::int64_t clock);
  [[nodiscard]] std::uint16_t control(std::int64_t clock);
  void set_limit(std::uint16_t value, std::int64_t clock);
  void set_control(std::uint16_t value, std::int64_t clock);

  void sync_state(emu::StateArchive& archive);

private:
  void catch_up(std::int64_t clock);
  void tick();
  void reached_zero();

  std::uint16_t limit_ = 0;
  std::uint16_t count_ = 0;
  std::uint8_t control_ = 0;
  bool request_ = false;        // the interrupt nobody takes: from the second zero on, FL is set
  std::int64_t prescaled_ = 0;  // how many times 128 clocks have gone by
};

} // namespace vitrine::devices
