// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/lib/formats/vt_cas.cpp (the VTech 1 cassette waveform: the 3600 Hz sample rate, the three
// short cycles of a 1 and the one short then long cycle of a 0, and the 8000-sample silence before a block).
// Modifications: the waveform is emitted as pulse periods in 3.5 MHz T-states for Vitrine's shared tape deck.

#include "cores/vtech/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::vtech {

namespace {

// MAME's vtech1 format: 600 * 6 samples a second, six samples a bit.
constexpr int kSampleRate = 3600;
constexpr int kSamplesPerBit = 6;
constexpr int kLeadSamples = 8000;  // CODE_HEADER: two and a quarter seconds of silence

constexpr double kTstatesPerSample = 3'500'000.0 / kSampleRate;

// Collects a run of equal samples as one period in 3.5 MHz T-states; the fraction of a T-state is carried so a
// long tape keeps its rate.
class Emitter {
public:
  explicit Emitter(devices::TapeBlock& block) : block_(block) {}

  void sample(bool high) {
    if (have_level_ && high == level_) {
      ++run_;
      return;
    }
    flush();
    level_ = high;
    run_ = 1;
    have_level_ = true;
  }

  void samples(int count, bool high) {
    for (int i = 0; i < count; ++i) {
      sample(high);
    }
  }

  void flush() {
    if (run_ == 0) {
      return;
    }
    carry_ += static_cast<double>(run_) * kTstatesPerSample;
    const auto whole = static_cast<int>(carry_);
    carry_ -= whole;
    if (whole > 0) {
      block_.add_period(whole, level_);
    }
    run_ = 0;
  }

  // A bit as MAME's vtech1_fill_wave_byte makes it, then the level left by the byte is where the next starts.
  void bit(bool one) {
    sample(true);
    sample(false);
    if (one) {
      sample(true);
      sample(false);
      sample(true);
      sample(false);
    } else {
      sample(true);
      sample(true);
      sample(false);
      sample(false);
    }
  }

  void byte(std::uint8_t value) {
    for (int i = 7; i >= 0; --i) {
      bit(((value >> i) & 1) != 0);
    }
  }

private:
  devices::TapeBlock& block_;
  double carry_ = 0.0;
  int run_ = 0;
  bool level_ = false;
  bool have_level_ = false;
};

} // namespace

bool is_cvz(std::span<const std::uint8_t> data) {
  // The VZ emulator's tape file: a leader of &80 bytes. It has no signature of its own, so its extension is the
  // reliable guide; this test is only a fallback.
  return data.size() > 256 && data[0] == 0x80 && data[255] == 0x80;
}

std::vector<devices::TapeBlock> read_vtech_tape(std::span<const std::uint8_t> data, std::string name) {
  devices::TapeBlock block;
  block.type = devices::TapeBlockType::CasData;
  block.initial_level = false;
  block.data.assign(data.begin(), data.end());
  Emitter emitter(block);
  emitter.samples(kLeadSamples, false);
  // After the first zero byte, the one that ends the file name, MAME's generic_fill_wave holds the line low for
  // two bit times: a real recording has that pause, because the ROM stops reading to print "LOADING <name>" and
  // would miss the start address's first bits without it.
  bool paused_after_name = false;
  for (const auto value : data) {
    emitter.byte(value);
    if (!paused_after_name && value == 0) {
      emitter.samples(2 * kSamplesPerBit, false);
      paused_after_name = true;
    }
  }
  emitter.samples(kLeadSamples, false);
  emitter.flush();
  block.add_info(devices::TapeInfo::Title, std::move(name) + " (" + std::to_string(data.size()) + " bytes)");
  block.add_info(devices::TapeInfo::Bytes, std::to_string(data.size()));
  return {std::move(block)};
}

} // namespace vitrine::cores::vtech
