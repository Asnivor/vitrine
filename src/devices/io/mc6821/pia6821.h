// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2003-2026 Ciaran Anscomb
// Derived from: XRoar @ 0b5fe36a src/mc6821.c and src/mc6821.h (XRoar, a Dragon/Tandy CoCo emulator, GPL-3.0-or-later)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A class with its timed events as
// absolute times the machine runs (no event queue or delegates), savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <limits>

namespace vitrine::devices {

// Motorola's MC6821 PIA in full (README.md): two sides, each with its data, direction and control registers,
// the Cx1 interrupt inputs (either edge), Cx2 as an interrupt input or an output (set/reset, or the read/write
// strobes restored by Cx1 or E), the IRQA/IRQB outputs with the ~1 us delay from an active edge (the data sheet's
// tRS3), and the ports' electrical behaviour: side A has pull-ups (an input reads high unless the outside sinks
// it), side B drives both ways (sources and sinks, as XRoar models them).
//
// Time is the owner's: every call that may start a delay takes `now`, and the owner runs run_events() when
// next_event() comes. A side's outputs (out_*, Cx2) change in write(), set_cx1() and run_events(); the owner
// looks at them after each.
//
// (`Mc6821` beside it is the simple model the Opus Discovery uses: no interrupts, CB2's strobe instantaneous.)
class Pia6821 {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  struct Side {
    std::uint8_t control = 0, direction = 0, output = 0;
    bool cx1 = false, cx2 = false;
    std::uint8_t irq1_received = 0, irq2_received = 0;  // the control register's bits 7 and 6
    bool irq = false;
    // the pins: side A is only sinks (pull-ups); side B sources and sinks
    std::uint8_t out_source = 0, out_sink = 0xFF, in_source = 0, in_sink = 0xFF;
    bool cx2_out_source = false, cx2_out_sink = true, cx2_in_source = false, cx2_in_sink = true;
    // the timed events: IRQ after its delay, a strobe's fall, its E restore (kNever: none)
    std::int64_t irq_at = kNever, strobe_at = kNever, restore_at = kNever;
  };
  Side a, b;

  // Delays in the owner's time units (defaults: 14.31818 MHz ticks, XRoar's): tRS3, and the strobes'.
  int irq_delay = 14;
  int read_strobe_delay = 8, read_restore_delay = 24;
  int write_strobe_delay = 16, write_restore_delay = 48;

  Pia6821() { reset(); }
  void reset();

  // The CPU's access: RS1/RS0 in `reg`. A read of a data register clears that side's interrupt flags (the owner
  // updates the inputs first: in_sink/in_source).
  std::uint8_t read(int reg, std::int64_t now);
  void write(int reg, std::uint8_t value, std::int64_t now);
  // A register as a read would give it, without a read's side effects (tools).
  [[nodiscard]] std::uint8_t peek(int reg) const;

  // The level at Cx1 (an interrupt input whose active edge CRx bit 1 picks).
  void set_cx1(Side& side, bool level, std::int64_t now);
  // After changing Cx2's in_sink/in_source (an input): may interrupt.
  void update_ca2(std::int64_t now) { update_cx2(a, ca2(), now); }
  void update_cb2(std::int64_t now) { update_cx2(b, cb2(), now); }
  // After changing the ports' in_sink/in_source: recompute (nothing timed).
  void update_a() { a.out_sink = static_cast<std::uint8_t>(~(~a.output & a.direction)); }
  void update_b() {
    b.out_source = static_cast<std::uint8_t>(b.output & b.direction);
    b.out_sink = static_cast<std::uint8_t>(b.output | ~b.direction);
  }

  // What the outside sees.
  [[nodiscard]] std::uint8_t value_a() const { return static_cast<std::uint8_t>(a.out_sink & a.in_sink); }
  [[nodiscard]] std::uint8_t value_b() const {
    return static_cast<std::uint8_t>((b.out_source | b.in_source) & b.out_sink & b.in_sink);
  }
  [[nodiscard]] bool ca2() const { return a.cx2_out_sink && a.cx2_in_sink; }
  [[nodiscard]] bool cb2() const { return (b.cx2_out_source || b.cx2_in_source) && b.cx2_out_sink && b.cx2_in_sink; }
  [[nodiscard]] bool irqa() const { return a.irq; }
  [[nodiscard]] bool irqb() const { return b.irq; }

  [[nodiscard]] std::int64_t next_event() const { return next_; }
  // Runs every event due by `now`, in time order.
  void run_events(std::int64_t now) {
    if (next_ <= now) {
      take_events(now);
    }
  }

  void sync_state(emu::StateArchive& ar);

private:
  static bool irq1_enabled(const Side& s) { return (s.control & 0x01) != 0; }
  static bool irq2_enabled(const Side& s) { return (s.control & 0x28) == 0x08; }
  void write_cr(Side& s, std::uint8_t d);
  void update_cx2(Side& s, bool level, std::int64_t now);
  void recompute_next();
  void take_events(std::int64_t now);

  std::int64_t next_ = kNever;
};

} // namespace vitrine::devices
