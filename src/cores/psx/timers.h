// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::psx {

// The eleven interrupt inputs latch rising edges independently of I_MASK.
// Acknowledging I_STAT while a peripheral is still asserting its line does
// not generate another request (psx-spx Interrupt Acknowledge).
class Interrupts {
public:
  void sync_state(emu::StateArchive& archive);
  enum Source : unsigned {
    kVblank, kGpu, kCdrom, kDma, kTimer0, kTimer1, kTimer2, kPad, kSerial, kSpu, kLightpen
  };

  void line(Source source, bool asserted);
  void pulse(Source source);
  void acknowledge(unsigned value) { status_ &= value; }
  void set_mask(unsigned value) { mask_ = value & 0x7ff; }
  unsigned status() const { return status_; }
  unsigned mask() const { return mask_; }
  bool pending() const { return (status_ & mask_) != 0; }

private:
  unsigned levels_ = 0, status_ = 0, mask_ = 0;
};

// PlayStation root counters. The board advances a span of CPU and dot clocks
// up to the next GPU blanking transition, then supplies the changed level.
// Each counter skips directly to a comparison or wrap (psx-spx Timers).
class Timers {
public:
  void sync_state(emu::StateArchive& archive);
  enum Port : unsigned { kCount = 0, kMode = 4, kTarget = 8 };
  unsigned read(unsigned index, Port port);
  void write(unsigned index, Port port, unsigned value);
  void advance(unsigned clocks, unsigned dots, Interrupts& interrupts);
  unsigned quiet() const; // CPU clocks before which no counter can interrupt; the line's edges aside
  void hblank(bool blank, Interrupts& interrupts);
  void vblank(bool blank, Interrupts& interrupts);

private:
  struct Counter {
    unsigned count = 0, mode = 0x400, target = 0;
    bool blank = false, fired = false, hold = false, started = false;
  };

  void gate(unsigned index, bool blank);
  bool running(unsigned index) const;
  void tick(unsigned index, unsigned clocks, Interrupts& interrupts);
  void request(unsigned index, Interrupts& interrupts);

  std::array<Counter, 3> counters_{};
  unsigned divider_ = 0;
};

} // namespace vitrine::cores::psx
