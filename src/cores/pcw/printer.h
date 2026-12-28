// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) Kevin Thacker (MAME's PCW driver)
// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/pcw.cpp (license:GPL-2.0+, copyright-holders:Kevin Thacker): the printer
//               controller's port wiring (the pins, the serial shift register driving the two steppers, the 555
//               monostables timing the steppers and the pins, the bail bar, the head's sensor), the steppers' tables.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/cpu/mcs48/mcs48.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pcw {

// The PCW8256's and PCW8512's printer controller: an 8041 (its ROM 40026) on the gate array's ports &FC (data) and
// &FD (status, command), driving the 9-pin dot-matrix printer's head, its two steppers (the head across, the paper
// up) through a shift register, and reading the bail bar and the head's left-margin sensor. CP/M and LocoScript ask
// it for the printer's state as they start. The paper itself isn't kept (no printout yet).
//
// The 8041 runs at 11 MHz (a machine cycle 15 clocks): 60/11 of the Z80's 4 MHz cycles. Its time is counted in
// elevenths of a Z80 cycle.
class Printer8041 {
public:
  explicit Printer8041(std::span<const std::uint8_t> rom);

  void reset(std::int64_t now_cycles);
  // Runs the controller up to the Z80's cycle `now` (the frame's).
  void catch_up(std::int64_t now_cycles);
  // The frame ended: its clocks start again from 0.
  void end_frame(std::int64_t frame_cycles);

  std::uint8_t read(bool status) {
    return mcu_.host_read(status);
  }
  void write(bool command, std::uint8_t v) { mcu_.host_write(command, v); }

  [[nodiscard]] int head_position() const { return headpos_; }
  [[nodiscard]] std::uint32_t paper_fed() const { return paper_feed_; }
  [[nodiscard]] std::uint64_t pins_fired() const { return pins_fired_; }

  void sync_state(emu::StateArchive& ar);

private:
  struct Link {
    Printer8041* p;
    std::uint8_t port_in(int port);
    void port_out(int port, std::uint8_t v);
    std::uint8_t bus_in() { return 0xFF; }
    void bus_out(std::uint8_t) {}
    bool t0() { return p->headpos_ != 0; } // (the head away from the left margin)
    bool t1() { return true; }             // (paper in)
    bool irq() { return false; }
  };
  friend struct Link;

  void p2_written(std::uint8_t v);
  void stepper();
  void fire_pins();

  static constexpr std::int64_t kUnits = 11;     // a Z80 cycle, in this clock's units
  static constexpr std::int64_t kMcuCycle = 60;  // an 8041 machine cycle
  // the monostables: 1.1 R C (22K with 10 nF, the steppers; with 6.8 nF, the pins): in Z80 cycles, x 11
  static constexpr std::int64_t kStepperDelay = 968 * kUnits;
  static constexpr std::int64_t kPinsDelay = 658 * kUnits;
  static constexpr int kWidth = 80 * 16;

  std::vector<std::uint8_t> rom_;        // (with MAME's patch: the boot program's feed skipped)
  devices::Mcs48<Link> mcu_;
  std::int64_t time_ = 0;                 // the controller's clock (elevenths of a Z80 cycle)
  std::int64_t stepper_due_ = -1, pins_due_ = -1;
  std::uint16_t pins_ = 0;
  std::uint8_t p2_ = 0, p2_prev_ = 0;
  std::uint8_t shift_ = 0, shift_output_ = 0;
  std::uint8_t head_motor_ = 0, feed_motor_ = 0;
  std::int16_t headpos_ = 0;
  std::uint32_t paper_feed_ = 0;
  std::uint64_t pins_fired_ = 0;          // (not state: for tests)
};

} // namespace vitrine::cores::pcw
