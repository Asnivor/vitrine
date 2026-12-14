// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Intel 8253 programmable interval timer. The Sharp MZ feeds the three CLK pins
// independently. clock() takes falling edges and returns the number of falling
// OUT edges so that machines can wire counters in series.
class I8253 {
public:
  void reset() { counters_ = {}; }
  void write(int port, std::uint8_t value);
  std::uint8_t read(int port);
  void gate(int channel, bool high);
  int clock(int channel, int edges = 1);
  bool output(int channel) const { return counters_[channel].output_; }
  void sync_state(emu::StateArchive& archive);

private:
  enum Mode { kTerminal, kOneShot, kRate, kSquare, kSoftwareStrobe, kHardwareStrobe };
  enum Access { kLatch, kLow, kHigh, kPair };

  struct Counter {
    Mode mode_ = kTerminal;
    Access access_ = kPair;
    bool bcd_ = false;
    bool gate_ = false;
    bool output_ = false;
    bool programmed_ = false;
    bool load_ = false;
    bool running_ = false;
    bool latched_ = false;
    bool read_high_ = false;
    bool write_high_ = false;
    std::uint16_t latch_ = 0;
    std::uint16_t reload_ = 0;
    std::uint8_t low_ = 0;
    int count_ = 0;

    int divisor() const;
    std::uint16_t visible() const;
    void tick();
  };
  std::array<Counter, 3> counters_{};
};

} // namespace vitrine::devices
