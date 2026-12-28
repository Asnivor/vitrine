// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol
// Derived from: MAME @ db241df3f0 src/lib/formats/trs_cas.cpp (the slow format's cell and the fast format's tones)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The .cas signal, from MAME's trs_cas.cpp (BSD-3-Clause, Wilbert Pol): the slow format's 44-sample
// cell (32 of silence, then a 6-sample signal pulse) and the fast format's 16 or 32 samples a bit,
// both written at 44.1 kHz in the reference. Pulse periods are converted to the tape framework's
// 3.5 MHz T-states while accumulating, so a long tape does not drift.

#include "cores/trs80/tape.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::trs80 {

namespace {

constexpr int kSampleHz = 44100;
constexpr int kTapeHz = 3'500'000;
constexpr int kSlowPulse = 44;  // samples: 32 of silence, 6 high and 6 low
constexpr int kSlowSilence = 32;
constexpr int kSlowHigh = 6;

class Builder {
public:
  explicit Builder(double speed) : tape_hz_(static_cast<long long>(kTapeHz / speed)) {}

  void add(int samples, bool level) {
    if (samples <= 0) {
      return;
    }
    if (!periods_.empty() && levels_.back() == level) {
      periods_.back() += samples;
      return;
    }
    periods_.push_back(samples);
    levels_.push_back(level);
  }
  // The whole tape in 3.5 MHz T-states.
  devices::TapeBlock block(std::size_t bytes) {
    devices::TapeBlock block;
    block.type = devices::TapeBlockType::CasData;
    block.initial_level = false;
    block.add_info(devices::TapeInfo::DataBytes, std::to_string(bytes));
    for (std::size_t i = 0; i < periods_.size(); ++i) {
      const long long from = static_cast<long long>(samples_) * tape_hz_;
      samples_ += periods_[i];
      const long long to = static_cast<long long>(samples_) * tape_hz_;
      const int period = static_cast<int>((to + kSampleHz / 2) / kSampleHz - (from + kSampleHz / 2) / kSampleHz);
      block.add_period(period > 0 ? period : 1, levels_[i] != 0);
    }
    return block;
  }

private:
  std::vector<int> periods_;
  std::vector<bool> levels_;
  long long samples_ = 0;
  long long tape_hz_;
};

bool fast_format(std::span<const std::uint8_t> data) { return !data.empty() && data[0] == 0x55; }

} // namespace

bool is_trs80_cas(std::span<const std::uint8_t> data, bool& model_iii) {
  if (data.empty()) {
    return false;
  }
  model_iii = fast_format(data);
  if (model_iii) {
    std::size_t i = 0;
    while (i < data.size() && data[i] == 0x55) {
      ++i;
    }
    return i < data.size() && data[i] == 0x7F;
  }
  std::size_t i = 0;
  while (i < data.size() && data[i] == 0x00) {
    ++i;
  }
  return i < data.size() && data[i] == 0xA5;
}

std::vector<devices::TapeBlock> read_trs80_cas(std::span<const std::uint8_t> data, double speed) {
  bool fast = false;
  if (!is_trs80_cas(data, fast)) {
    throw std::runtime_error("Not a TRS-80 .cas tape: it has neither the A5 nor the 55 leader");
  }
  Builder b(speed);
  bool after_leader = false;
  for (std::size_t i = 0; i < data.size(); ++i) {
    const std::uint8_t byte = data[i];
    for (int bit = 7; bit >= 0; --bit) {
      const bool one = ((byte >> bit) & 1) != 0;
      if (fast) {
        // one tone a bit: 8 samples high and low for a 1, 16 for a 0 (1500 baud)
        const int samples = one ? 8 : 16;
        b.add(samples, true);
        b.add(samples, false);
      } else {
        // the signal pulse, then the bit's pulse (a 0 has none)
        b.add(kSlowSilence, false);
        b.add(kSlowHigh, true);
        b.add(kSlowHigh, false);
        if (one) {
          b.add(kSlowSilence, false);
          b.add(kSlowHigh, true);
          b.add(kSlowHigh, false);
        } else {
          b.add(kSlowPulse, false);  // the data cell is silence: 44 samples between falling edges
        }
      }
    }
    // A slow tape gets one cell of silence after its A5 sync while the ROM starts reading. A fast tape gets none (as
    // MAME's encoder): its bits run on without a break from the 7F sync, and a gap there loses the byte alignment.
    if (!fast && !after_leader && byte == 0xA5) {
      after_leader = true;
      b.add(kSlowPulse, false);
    }
  }
  b.add(kSlowPulse, false);
  b.add(kSlowPulse, false);
  auto block = b.block(data.size());
  block.add_info(devices::TapeInfo::Title, fast ? "1500 baud data" : "500 baud data");
  return {std::move(block)};
}

} // namespace vitrine::cores::trs80