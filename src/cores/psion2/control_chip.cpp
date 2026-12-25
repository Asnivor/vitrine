// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/psion2/control_chip.h"

namespace vitrine::cores::psion2 {

bool ControlChip::advance(int cycles) {
  divider_ += cycles;
  if (divider_ < tick_cycles_) {
    return false;
  }
  divider_ -= tick_cycles_;
  if (interrupts_) {
    return true;
  }
  clock_counter();
  return false;
}

void ControlChip::power_on() {
  divider_ = 0;
  counter_ = 0;
  interrupts_ = false;
}

void ControlChip::sync_state(emu::StateArchive& archive) {
  archive.section("control_chip", 1, [&] {
    archive.sync("divider", divider_);
    archive.sync("counter", counter_);
    archive.sync("interrupts", interrupts_);
  });
}

} // namespace vitrine::cores::psion2
