// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/amstrad/pc1512.cpp (github.com/mamedev/mame): the bits of the system ports
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "emu/controller.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>

namespace vitrine::cores::ibmpc {

// What the Amstrad PC1512 and PC1640 have where a PC has its 8255 and switches: ports 60h to 7Fh. Two registers hold
// what the BIOS has found and shows it to programs as a PC's switches, the mouse's movements are counted, and a
// clock keeps the settings on batteries. The mouse's buttons are keys of the keyboard's.
class AmstradSystem {
public:
  AmstradSystem(emu::ControllerDefinition& controller, int year);

  void reset();
  void update(const emu::InputFrame& input);
  // The clock runs to here.
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return clock_time_ + (interrupts_ ? kClockStep : kIdleStep); }

  // Port 60h while it shows what is fitted, and 62h, whose half port B's bit 2 chooses.
  [[nodiscard]] std::uint8_t fitted() const { return fitted_; }
  [[nodiscard]] std::uint8_t memory(bool low) const {
    return low ? memory_ & 15 : static_cast<std::uint8_t>(memory_ >> 4);
  }
  void set_fitted(std::uint8_t value);
  void set_memory(std::uint8_t value) { memory_ = value; }

  // Ports 70h to 7Fh.
  std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);

  [[nodiscard]] bool clock_interrupt() const { return clock_.irq(); }
  [[nodiscard]] devices::Mc146818& clock() { return clock_; }
  [[nodiscard]] const devices::Mc146818& clock() const { return clock_; }

  void sync_state(emu::StateArchive& archive);

private:
  // A quarter of the clock's shortest interrupt.
  static constexpr std::int64_t kClockStep = 30 * kMicrosecond;
  static constexpr std::int64_t kIdleStep = 5000 * kMicrosecond;

  devices::Mc146818 clock_;
  std::int64_t clock_time_ = 0;
  bool interrupts_ = false; // the clock has been told to give some
  std::size_t axis_x_;
  std::size_t axis_y_;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t fitted_ = 0;
  std::uint8_t memory_ = 0;
};

} // namespace vitrine::cores::ibmpc
