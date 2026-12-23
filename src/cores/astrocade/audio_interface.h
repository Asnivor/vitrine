// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::astrocade {

// The Bally BASIC Audio Interface: a box in the third hand control's socket that turns a recording of 300 baud
// (a 1 is eight cycles of 2400 Hz, a 0 four of 1200 Hz) into bits. Each bit goes on the line of the stick's "up"
// contact, and a pulse on the light pen's input says that it is there.
class AudioInterface {
public:
  // Ticks of the machine's clock in one second.
  explicit AudioInterface(int clock_hz) : clock_hz_(clock_hz) {}

  void reset();
  // The tape's signal now; true when it completes a bit.
  bool signal(bool level, std::int64_t clock);
  [[nodiscard]] bool bit() const { return bit_; }

  void sync_state(emu::StateArchive& archive);

private:
  int clock_hz_;
  bool level_ = false;
  bool bit_ = false;
  bool mark_ = false; // the cycles being counted are 2400 Hz
  int cycles_ = 0;
  std::int64_t rose_at_ = 0;
};

} // namespace vitrine::cores::astrocade
