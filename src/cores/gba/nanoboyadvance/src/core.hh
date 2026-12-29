// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/core.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/scheduler.hh>

#include "arm/arm7tdmi.hh"
#include "bus/bus.hh"
#include "hw/apu/apu.hh"
#include "hw/ppu/ppu.hh"
#include "hw/dma/dma.hh"
#include "hw/irq/irq.hh"
#include "hw/keypad/keypad.hh"
#include "hw/timer/timer.hh"

namespace nba::core {

// (Vitrine) Without its interface class, settings and devices: Vitrine's core has these parts in its hands.
struct Core {
  static constexpr int kCyclesPerFrame = 280896;

  Core();

  void Reset(bool skip_bios);
  // One instruction; or, while the processor is halted, up to the next event, but not past `limit`.
  void Step(u64 limit);
  bool Halted() const { return bus.hw.haltcnt != Bus::Hardware::HaltControl::Run; }

  void Sync(Archive& archive);

  Scheduler scheduler;

  arm::ARM7TDMI cpu;
  IRQ irq;
  DMA dma;
  APU apu;
  PPU ppu;
  Timer timer;
  KeyPad keypad;
  Bus bus;

private:
  void SkipBootScreen();
};

} // namespace nba::core
