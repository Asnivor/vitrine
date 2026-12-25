// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/z80dart/z80dart.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::cpm {

// A COM8116 or its like: a crystal divided into two of sixteen baud rates, times sixteen, for the two channels of a
// serial chip. It runs a channel only while the channel sends, for what arrives comes in whole characters.
class SerialClock {
public:
  explicit SerialClock(std::int64_t cpu_hz) : tenths_(cpu_hz * 10) {}

  // One of the sixteen rates, by the four bits that choose it.
  void select(int channel, std::uint8_t value) { set_rate(channel, kRates[value & 0x0F]); }
  void set_rate(int channel, std::int32_t tenths_of_baud) { rate_[index(channel)] = tenths_of_baud; }

  void run_to(std::int64_t time, devices::Z80Dart& chip) {
    const auto elapsed = time - time_;
    time_ = time;
    for (int channel = 0; channel < 2; ++channel) {
      auto& phase = phase_[index(channel)];
      if (!chip.tx_busy(channel)) {
        phase = 0;
        continue;
      }
      phase += elapsed * rate_[index(channel)] * 16;
      while (phase >= tenths_) {
        phase -= tenths_;
        chip.clock(channel);
      }
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("serial_clock", 1, [&] {
      archive.sync("time", time_);
      for (std::size_t channel = 0; channel < rate_.size(); ++channel) {
        archive.sync("rate", rate_[channel]);
        archive.sync("phase", phase_[channel]);
      }
    });
  }

private:
  static constexpr std::array<std::int32_t, 16> kRates = {500,    750,    1100,   1345,   1500,   3000,
                                                          6000,   12'000, 18'000, 20'000, 24'000, 36'000,
                                                          48'000, 72'000, 96'000, 192'000};
  static std::size_t index(int channel) { return static_cast<std::size_t>(channel & 1); }

  std::int64_t tenths_; // the CPU's cycles in ten seconds
  std::int64_t time_ = 0;
  std::array<std::int32_t, 2> rate_{3000, 3000};
  std::array<std::int64_t, 2> phase_{};
};

} // namespace vitrine::cores::cpm
