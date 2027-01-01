// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// Intel 8253 programmable interval timer, or its successor the 8254, which adds the read-back command (each counter's
// status, and several latched at once), or the Soviet KR580VI53 as measured on a Vector-06C: a new count takes one more
// CLK to arrive, and a control word stops a counter without clearing it, so that modes 1 and 5 count on from the old
// value until their trigger. The Sharp MZ feeds the three CLK pins
// independently. clock() takes falling edges and returns the number of falling
// OUT edges so that machines can wire counters in series.
class I8253 {
public:
  enum class Part : std::uint8_t { k8253, k8254, kKr580Vi53 };
  explicit I8253(Part part = Part::k8253) : part_(part) {}

  void reset() { counters_ = {}; }
  // A count is loaded by the first whole CLK pulse after the write. `clock_high` says that CLK was high as the write
  // ended, so the falling edge to come isn't one.
  void write(int port, std::uint8_t value, bool clock_high = false);
  std::uint8_t read(int port);
  void gate(int channel, bool high);
  int clock(int channel, int edges = 1);
  // The frequency of a periodic OUT pin from its input clock.
  [[nodiscard]] std::int64_t output_hz(int channel, std::int64_t input_hz) const;
  // The CLK edges until OUT may next change, never too many; INT_MAX if nothing is counting.
  [[nodiscard]] int clocks_to_change(int channel) const;
  // How many of the clocks to come are sure to leave the channel's output as it is, and those clocks all at once: for a
  // machine that only wants to hear of a change. The count is exact after them.
  [[nodiscard]] int quiet_clocks(int channel) const;
  void skip(int channel, int clocks);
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
    bool load_late_ = false; // written with CLK high: the next falling edge doesn't load it
    bool running_ = false;
    bool latched_ = false;
    bool read_high_ = false;
    bool write_high_ = false;
    std::uint16_t latch_ = 0;
    std::uint16_t reload_ = 0;
    std::uint8_t low_ = 0;
    int count_ = 0;

    bool null_ = true; // the 8254's NULL COUNT: what was written isn't in the counter yet
    bool status_latched_ = false;
    std::uint8_t status_ = 0;

    int delay_ = 0;         // the KR580VI53's CLK edges until it takes any notice of a count just written
    bool coasting_ = false; // and it counts down from what it held, with no trigger yet

    int divisor() const;
    void latch_count();
    std::uint8_t status() const;
    std::uint16_t visible() const;
    int quiet() const;
    void skip(int clocks);
    void tick();
  };
  void read_back(std::uint8_t value);

  Part part_;
  std::array<Counter, 3> counters_{};
};

} // namespace vitrine::devices
