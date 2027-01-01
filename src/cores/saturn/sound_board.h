// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/scsp/scsp.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>

namespace vitrine::cores::saturn {

// The Saturn's sound: the SCSP with its 512K, and the 68EC000 that runs from there.
class SoundBoard {
public:
  SoundBoard();
  ~SoundBoard();
  SoundBoard(const SoundBoard&) = delete;
  SoundBoard& operator=(const SoundBoard&) = delete;

  void power_on();
  void reset(); // the memory stays
  // The console's manager has the processor's reset line.
  void set_running(bool on);

  // The work of one slot of the SCSP, 16 of its clocks and 8 of the 68000's. True when there is a new sample.
  bool step();

  void write_memory(std::uint32_t at, std::uint16_t value, std::uint16_t mask) {
    const auto memory = chip_.memory();
    if ((mask & 0xFF00) != 0) {
      memory[at] = static_cast<std::uint8_t>(value >> 8);
    }
    if ((mask & 0xFF) != 0) {
      memory[at + 1] = static_cast<std::uint8_t>(value);
    }
  }

  [[nodiscard]] devices::Scsp& chip() { return chip_; }
  void sync_state(emu::StateArchive& archive);

  class Processor;

private:
  devices::Scsp chip_;
  std::unique_ptr<Processor> cpu_;
  bool running_ = false;
};

} // namespace vitrine::cores::saturn
