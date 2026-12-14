// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// Motorola MC6846 peripheral and timer, as wired to the TO7's E clock. The owner maps the
// mask ROM separately, supplies the input pins on reads and samples IRQ, CP2 and CTO after
// each register access or tick. Timer modes follow MAME's mc6846.cpp.
class Mc6846 {
public:
  enum Register { kCsr, kPcr, kDdr, kPort, kCsrMirror, kTcr, kCounterHigh, kCounterLow };
  enum Mode { kContinuous = 0, kDeferred = 0x10, kCascaded = 0x20, kSingleShot = 0x30 };

  void tick();
  std::uint8_t read(int reg, std::uint8_t inputs = 0);
  void write(int reg, std::uint8_t value);
  void set_cp1(bool level);
  void set_cp2(bool level);
  bool irq() const;
  bool cto() const;
  bool cp2() const { return cp2_output_; }
  std::uint8_t output() const { return port_ & direction_; }
  void sync_state(emu::StateArchive& archive);

private:
  int mode() const { return timer_control_ & 0x38; }
  void preset();
  void acknowledge(std::uint8_t mask);

  std::uint8_t flags_ = 0, armed_ = 0, control_ = 0x80, direction_ = 0, port_ = 0;
  std::uint8_t timer_control_ = 1, buffer_ = 0, divider_ = 0;
  std::uint16_t latch_ = 0xffff, counter_ = 0xffff;
  bool cp1_ = false, cp2_ = false, cp2_output_ = false;
  bool timer_output_ = false, pulse_pending_ = false;
};

} // namespace vitrine::devices
