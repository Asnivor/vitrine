// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/keypad/keypad.cc, changed for Vitrine (README.md)

#include <cassert>

#include <nba/common/compiler.hh>

#include "hw/keypad/keypad.hh"

namespace nba::core {

KeyPad::KeyPad(Scheduler& scheduler, IRQ& irq)
    : scheduler(scheduler)
    , irq(irq) {
  Reset();
}

void KeyPad::Reset() {
  input.value = 0x3FF;
  input.polled = false;
  input.keypad = this;
  control = {};
  control.keypad = this;
}

void KeyPad::SetKeyStatus(Key key, bool pressed) {
  const u16 bit = 1 << (int)key;

  if(pressed) {
    input.value &= ~bit;
  } else {
    input.value |=  bit;
  }

  UpdateIRQ();
}

void KeyPad::SetKeys(u16 down) {
  const u16 now = ~down & 0x3FF;

  if(now != input.value) {
    input.value = now;
    UpdateIRQ();
  }
}

void KeyPad::UpdateIRQ() {
  if(control.interrupt) {
    auto not_input = ~input.value & 0x3FF;

    if(control.mode == KeyControl::Mode::LogicalAND) {
      if(control.mask == not_input) {
        irq.Raise(IRQ::Source::Keypad);
      }
    } else if((control.mask & not_input) != 0) {
      irq.Raise(IRQ::Source::Keypad);
    }
  }
}

auto KeyPad::KeyInput::ReadByte(uint offset) -> u8 {
  polled = true;

  switch(offset) {
    case 0: return u8(value);
    case 1: return u8(value >> 8);
    default: break;
  }

  assert(false);
  return 0;
}

auto KeyPad::KeyControl::ReadByte(uint offset) -> u8 {
  switch(offset) {
    case 0: return u8(mask);
    case 1: return ((mask >> 8) & 3) | (interrupt ? 64 : 0) | (int(mode) << 7);
    default: break;
  }

  assert(false);
  return 0;
}

void KeyPad::KeyControl::WriteByte(uint offset, u8 value) {
  switch(offset) {
    case 0: {
      mask &= 0xFF00;
      mask |= value;
      break;
    }
    case 1: {
      mask &= 0x00FF;
      mask |= (value & 3) << 8;
      interrupt = value & 64;
      mode = Mode(value >> 7);
      break;
    }
    default: {
      assert(false);
    }
  }

  keypad->UpdateIRQ();
}

void KeyPad::KeyControl::WriteHalf(u16 value) {
  mask = value & 0x03FF;
  interrupt = value & 0x4000;
  mode = Mode(value >> 15);
  keypad->UpdateIRQ();
}

} // namespace nba::core
