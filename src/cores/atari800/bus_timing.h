// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/antic/antic.h"
#include "emu/state_archive.h"

namespace vitrine::cores::atari800 {

// How ANTIC and POKEY reach the 6502's pins, in the computers and in the 5200: each machine cycle the machine steps
// ANTIC, calls before_cpu(), clocks the CPU and calls after_cpu() unless ANTIC had the bus, and then end_cycle().
class BusTiming {
public:
  void reset() { *this = {}; }

  // `halted`: ANTIC has this cycle. `irq` is POKEY's line, `other_irq` that of whatever else is there.
  template <class Cpu>
  void before_cpu(Cpu& cpu, devices::Antic& antic, bool halted, bool irq, bool other_irq = false) {
    // ANTIC's NMI reaches the CPU's pin a cycle after the cycle it is raised in (Acid800's DLI timing)
    if (nmi_delay_ != 0 && --nmi_delay_ == 0) {
      cpu.set_nmi(true);
      nmi_hold_ = 1;
    }
    if (antic.take_nmi()) {
      nmi_delay_ = 1;
    }
    // (POKEY's IRQ reaches the CPU a cycle after IRQST shows it: Acid800's IRQ timing, IRQST to the IRQ's first
    // cycle 2-3 cycles)
    cpu.set_irq(irq_ || other_irq);
    irq_ = irq;
    if (!halted && antic.wsync_releasing()) {
      // the held read happens on the first cycle from 105 that ANTIC leaves the CPU; the CPU goes on after it
      if (rdy_armed_) {
        cpu.set_rdy(false);
        antic.wsync_done();
        rdy_armed_ = false;
      } else {
        rdy_armed_ = true;
      }
    }
  }

  template <class Cpu>
  void after_cpu(Cpu& cpu) {
    if (nmi_hold_ > 0 && --nmi_hold_ == 0) {
      cpu.set_nmi(false);
    }
  }

  template <class Cpu>
  void end_cycle(Cpu& cpu, devices::Antic& antic) {
    if (antic.wsync_assert_tick()) {
      cpu.set_rdy(true);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("nmi_hold", nmi_hold_);
    archive.sync("rdy_armed", rdy_armed_);
    archive.sync("nmi_delay", nmi_delay_);
    archive.sync("pokey_irq", irq_);
  }

private:
  int nmi_hold_ = 0;
  bool rdy_armed_ = false; // WSYNC's held read has been made at or after cycle 105
  int nmi_delay_ = 0;
  bool irq_ = false;
};

} // namespace vitrine::cores::atari800
