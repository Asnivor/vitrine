// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/irq/irq.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/integer.hh>
#include <nba/archive.hh>
#include <nba/scheduler.hh>

namespace nba::core {

namespace arm {
struct ARM7TDMI;
};

struct IRQ {
  enum class Source {
    VBlank,
    HBlank,
    VCount,
    Timer,
    Serial,
    DMA,
    Keypad,
    ROM
  };

  IRQ(arm::ARM7TDMI& cpu, Scheduler& scheduler);

  void Reset();
  auto ReadByte(int offset) const -> u8;
  auto ReadHalf(int offset) const -> u16;
  void WriteByte(int offset, u8  value);
  void WriteHalf(int offset, u16 value);
  void Raise(IRQ::Source source, int channel = 0);

  bool ShouldUnhaltCPU() const {
    return irq_available;
  }

  void Sync(Archive& archive);

private:
  enum Registers {
    REG_IE  = 0,
    REG_IF  = 2,
    REG_IME = 4
  };

  void OnWriteIO();
  void UpdateIEAndIF(u64 irq_available);
  void UpdateIRQLine(u64 irq_line);

  int pending_ime = 0;
  u16 pending_ie = 0;
  u16 pending_if = 0;

  int reg_ime = 0;
  u16 reg_ie = 0;
  u16 reg_if = 0;

  arm::ARM7TDMI& cpu;
  Scheduler& scheduler;
  bool irq_line = false;
  bool irq_available = false;
};

} // namespace nba::core
