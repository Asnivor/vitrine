// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/keypad/keypad.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/archive.hh>
#include <nba/scheduler.hh>

#include "hw/irq/irq.hh"

namespace nba {

enum class Key : u8 {
  A = 0,
  B = 1,
  Select = 2,
  Start = 3,
  Right = 4,
  Left = 5,
  Up = 6,
  Down = 7,
  R = 8,
  L = 9,
  Count = 10
};

namespace core {

struct KeyPad {
  KeyPad(Scheduler& scheduler, IRQ& irq);

  void Reset();
  void SetKeyStatus(Key key, bool pressed);
  // (Vitrine) All of them, a bit for each that is down.
  void SetKeys(u16 down);

  struct KeyInput {
    u16 value = 0x3FF;
    bool polled = false; // (Vitrine) a program looked at it

    KeyPad* keypad;

    auto ReadByte(uint offset) -> u8;
  } input;

  struct KeyControl {
    u16 mask = 0;
    bool interrupt = false;

    enum class Mode {
      LogicalOR  = 0,
      LogicalAND = 1
    } mode = Mode::LogicalOR;

    KeyPad* keypad;

    auto ReadByte(uint offset) -> u8;
    void WriteByte(uint offset, u8 value);
    void WriteHalf(u16 value);
  } control;

  void Sync(Archive& archive);

private:
  void UpdateIRQ();

  Scheduler& scheduler;
  IRQ& irq;
};

} // namespace core
} // namespace nba
