// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Intel's 80130, the iRMX 86 operating system's kernel on a chip: with the kernel's 16K ROM, an 8259A, and an 8254
// whose three counters run at the CPU's clock and are called SYSTICK, DELAY and BAUD (Intel, 80130/80130-2 data sheet).
// The ROM isn't here. Each output may be led to one of the interrupt inputs.
class I80130 {
public:
  static constexpr int kSystick = 0;
  static constexpr int kDelay = 1;
  static constexpr int kBaud = 2;

  // Which interrupt inputs SYSTICK and DELAY are wired to, or -1.
  I80130(int systick_input, int delay_input) : inputs_{systick_input, delay_input} {}

  void reset();

  // The even bytes of its sixteen ports.
  [[nodiscard]] std::uint8_t read(int port);
  void write(int port, std::uint8_t value);

  // SYSTICK and DELAY up to a time in the CPU's clocks.
  void run_to(std::int64_t clock);
  // When one of the two may next change.
  [[nodiscard]] std::int64_t next_event() const;
  // The BAUD counter on its own, for a machine that needs its edges in step with something else: how often its output
  // has fallen.
  int run_baud_to(std::int64_t clock);

  void set_request(int input, bool high) { interrupts_.set_request(input, high); }
  [[nodiscard]] bool interrupt() const { return interrupts_.interrupt(); }
  // The CPU's two acknowledge cycles.
  [[nodiscard]] std::uint8_t acknowledge();

  void sync_state(emu::StateArchive& archive);

private:
  I8259 interrupts_;
  I8253 timers_{I8253::Part::k8254};
  std::array<int, 2> inputs_;
  std::int64_t clock_ = 0;
  std::int64_t baud_clock_ = 0;
};

} // namespace vitrine::devices
