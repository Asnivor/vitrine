// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/via6522/via6522.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::victor9000 {

// Lets a 6522 only count its timers in the cycles in which nothing else can happen in it: with six of them cycle by
// cycle, they take more of the time than the processor does. What comes out is the same.
class ViaRest {
public:
  // The processor has used the chip.
  void wake() { cycles_ = 0; }

  // The first half of a cycle. `lines`: what the machine is about to drive into CA1, CA2, CB1 and CB2, as any number
  // that differs when they do.
  void start(devices::Via6522& via, int lines) {
    resting_ = cycles_ > 0 && lines == lines_;
    if (resting_) {
      --cycles_;
      via.skip(1);
      return;
    }
    lines_ = static_cast<std::uint8_t>(lines);
    static_cast<void>(via.phi2_leading());
  }
  // The second, after the machine has set the pins of those that aren't resting.
  void finish(devices::Via6522& via) {
    if (!resting_) {
      static_cast<void>(via.phi2_trailing());
      cycles_ = via.held_cycles();
    }
  }
  [[nodiscard]] bool resting() const { return resting_; }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("rest_cycles", cycles_);
    archive.sync("rest_lines", lines_);
  }

private:
  std::int32_t cycles_ = 0; // that it may rest for, if the lines stay as they are
  std::uint8_t lines_ = 0;
  bool resting_ = false; // in this cycle
};

} // namespace vitrine::cores::victor9000
