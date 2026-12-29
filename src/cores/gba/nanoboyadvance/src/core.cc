// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/core.cc, changed for Vitrine (README.md)

#include <algorithm>

#include "bus/io.hh"
#include "core.hh"

namespace nba::core {

Core::Core()
    : cpu(scheduler, bus)
    , irq(cpu, scheduler)
    , dma(bus, irq, scheduler)
    , apu(scheduler, dma)
    , ppu(scheduler, irq, dma)
    , timer(scheduler, irq, apu)
    , keypad(scheduler, irq)
    , bus(scheduler, {cpu, irq, dma, apu, ppu, timer, keypad}) {
}

void Core::Reset(bool skip_bios) {
  scheduler.Reset();
  cpu.Reset();
  irq.Reset();
  dma.Reset();
  timer.Reset();
  apu.Reset();
  ppu.Reset();
  bus.Reset();
  keypad.Reset();
  bus.memory.rom.Reset();

  if(skip_bios) {
    SkipBootScreen();
  }
}

void Core::Step(u64 limit) {
  using HaltControl = Bus::Hardware::HaltControl;

  if(bus.hw.haltcnt == HaltControl::Run) {
    cpu.Run();
    return;
  }

  if(!irq.ShouldUnhaltCPU()) {
    if(dma.IsRunning()) {
      dma.Run();
    }

    if(!irq.ShouldUnhaltCPU()) { // can become true during the DMA
      const u64 left = limit > scheduler.GetTimestampNow() ? limit - scheduler.GetTimestampNow() : 1;
      bus.Step((int)std::min<u64>(left, scheduler.GetTimestampTarget() - scheduler.GetTimestampNow()));
    }
  }

  if(irq.ShouldUnhaltCPU()) {
    bus.Step(1);
    bus.hw.haltcnt = HaltControl::Run;
  }
}

void Core::SkipBootScreen() {
  cpu.SwitchMode(arm::MODE_SYS);
  cpu.state.bank[arm::BANK_SVC][arm::BANK_R13] = 0x03007FE0;
  cpu.state.bank[arm::BANK_IRQ][arm::BANK_R13] = 0x03007FA0;
  cpu.state.r13 = 0x03007F00;
  cpu.state.r14 = 0x08000000;
  cpu.state.r15 = 0x08000000;
  cpu.state.cpsr.f.mask_irq = 0; // (Vitrine) as the BIOS leaves it
  cpu.state.cpsr.f.mask_fiq = 0;
  bus.memory.latch.bios = read<u32>(bus.memory.bios.data(), 0xE4); // (Vitrine) the last that it would have fetched

  // (Vitrine) and its registers: Sonic Advance takes a port without 8000h for a start through the link cable.
  bus.hw.WriteHalf(DISPCNT, 0x0080);
  bus.hw.WriteHalf(BG2PA, 0x0100);
  bus.hw.WriteHalf(BG2PD, 0x0100);
  bus.hw.WriteHalf(BG3PA, 0x0100);
  bus.hw.WriteHalf(BG3PD, 0x0100);
  bus.hw.WriteHalf(SOUNDCNT_H, 0x000E);
  bus.hw.WriteHalf(RCNT, 0x8000);
  bus.hw.postflg = 1;
}

} // namespace nba::core
