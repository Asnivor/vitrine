// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Antoine Mine
// Copyright (C) Antoine Mine' 2006
// Derived from: MAME @ db241df3f0 src/devices/machine/mc6846.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6846/mc6846.h"

namespace vitrine::devices {
namespace {
constexpr int kTimeout = 1, kCp1Flag = 2, kCp2Flag = 4, kComposite = 0x80;
constexpr int kDataReset = 0x80, kCp2Output = 0x20, kCp2Level = 8;
constexpr int kCp1Enable = 1, kCp1Rising = 2, kCp2Enable = 8, kCp2Rising = 0x10;
constexpr int kHold = 1, kDivideEight = 4, kComparison = 8, kTimerEnable = 0x40, kDrive = 0x80;
} // namespace

bool Mc6846::irq() const {
  return ((flags_ & kTimeout) != 0 && (timer_control_ & kTimerEnable) != 0) ||
         ((flags_ & kCp1Flag) != 0 && (control_ & kCp1Enable) != 0) ||
         ((flags_ & kCp2Flag) != 0 && (control_ & (kCp2Output | kCp2Enable)) == kCp2Enable);
}

bool Mc6846::cto() const { return timer_output_ && (mode() == kSingleShot || (timer_control_ & kDrive) != 0); }

void Mc6846::set_cp1(bool level) {
  if (level != cp1_ && level == ((control_ & kCp1Rising) != 0)) {
    flags_ |= kCp1Flag;
  }
  cp1_ = level;
}

void Mc6846::set_cp2(bool level) {
  if ((control_ & kCp2Output) == 0 && level != cp2_ && level == ((control_ & kCp2Rising) != 0)) {
    flags_ |= kCp2Flag;
  }
  cp2_ = level;
}

void Mc6846::preset() {
  counter_ = latch_;
  divider_ = 0;
  flags_ &= ~kTimeout;
  if (mode() != kCascaded) {
    timer_output_ = false;
  }
  pulse_pending_ = mode() == kSingleShot;
}

void Mc6846::tick() {
  if ((timer_control_ & (kHold | kComparison)) != 0) {
    return;
  }
  if ((timer_control_ & kDivideEight) != 0 && ++divider_ < 8) {
    return;
  }
  divider_ = 0;
  // MAME timer_one_shot raises CTO one prescaled clock after launch, only on the first period.
  if (pulse_pending_) {
    timer_output_ = true;
    pulse_pending_ = false;
  }
  if (counter_ != 0) {
    --counter_;
    return;
  }
  counter_ = latch_; // Zero counts too, giving N+1 clocks per period.
  flags_ |= kTimeout;
  switch (mode()) {
  case kContinuous:
  case kDeferred:
    timer_output_ = !timer_output_;
    break;
  case kCascaded:
    timer_output_ = (timer_control_ & kDrive) != 0;
    break;
  case kSingleShot:
    timer_output_ = false;
    break;
  }
}

void Mc6846::acknowledge(std::uint8_t mask) {
  // Only flags seen by the preceding CSR read are eligible (MAME mc6846_device::read).
  flags_ &= ~(armed_ & mask);
  armed_ &= ~mask;
}

std::uint8_t Mc6846::read(int reg, std::uint8_t inputs) {
  switch (reg) {
  case kCsr:
  case kCsrMirror:
    armed_ = flags_;
    return static_cast<std::uint8_t>(flags_ | (irq() ? kComposite : 0));
  case kPcr:
    return control_;
  case kDdr:
    return direction_;
  case kPort:
    if ((control_ & kDataReset) == 0) {
      acknowledge(kCp1Flag | kCp2Flag);
    }
    return static_cast<std::uint8_t>(output() | (inputs & ~direction_));
  case kTcr:
    return timer_control_;
  case kCounterHigh:
  case kCounterLow:
    acknowledge(kTimeout);
    return static_cast<std::uint8_t>(reg == kCounterHigh ? counter_ >> 8 : counter_);
  default:
    return 0;
  }
}

void Mc6846::write(int reg, std::uint8_t value) {
  switch (reg) {
  case kPcr:
    control_ = value;
    if ((value & kDataReset) != 0) {
      port_ = 0;
      direction_ = 0;
      flags_ &= ~(kCp1Flag | kCp2Flag);
    }
    if ((value & 0x30) == 0x30) { // CP2 manual output
      cp2_output_ = (value & kCp2Level) != 0;
    }
    break;
  case kDdr:
    if ((control_ & kDataReset) == 0) {
      direction_ = value;
    }
    break;
  case kPort:
    if ((control_ & kDataReset) == 0) {
      port_ = value;
      acknowledge(kCp1Flag | kCp2Flag);
    }
    break;
  case kTcr: {
    const bool held = (timer_control_ & kHold) != 0;
    timer_control_ = value;
    if (held || (value & kHold) != 0) {
      preset();
    }
    break;
  }
  case kCounterHigh:
    buffer_ = value; // The low byte commits both halves.
    break;
  case kCounterLow:
    latch_ = static_cast<std::uint16_t>((buffer_ << 8) | value);
    if (mode() == kContinuous) {
      preset(); // Mode 0 reloads immediately, mode 2 waits for underflow.
    }
    break;
  }
}

void Mc6846::sync_state(emu::StateArchive& archive) {
  archive.sync("flags", flags_);
  archive.sync("armed", armed_);
  archive.sync("control", control_);
  archive.sync("direction", direction_);
  archive.sync("port", port_);
  archive.sync("timer_control", timer_control_);
  archive.sync("buffer", buffer_);
  archive.sync("divider", divider_);
  archive.sync("latch", latch_);
  archive.sync("counter", counter_);
  archive.sync("cp1", cp1_);
  archive.sync("cp2", cp2_);
  archive.sync("cp2_output", cp2_output_);
  archive.sync("timer_output", timer_output_);
  archive.sync("pulse_pending", pulse_pending_);
}

} // namespace vitrine::devices
