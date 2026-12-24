// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <string>
#include <utility>

namespace vitrine::devices {

// The CDP1863 programmable tone generator: a clock divided by a fixed amount, then by the latch plus one, then by two
// for a square wave, let out while its output enable is high. The CDP1864 has the same divider inside.
//
// It has a clock of its own, seldom a whole part of the machine's, so its edges are timed in 65536ths of the machine's
// clock. A new latch value is taken at the counter's next reload, as the part does it.
//
// The machine calls run_until() before every change, and at the frame's end end_frame().
class Cdp1863 {
public:
  Cdp1863(std::string id, int machine_hz) : id_(std::move(id)), machine_hz_(machine_hz) {}

  // `hz` divided by `prescaler`, 4 for the CLK1 pin and 8 for CLK2; 0 Hz stops it.
  void set_clock(int hz, int prescaler) {
    clock_hz_ = hz;
    prescaler_ = prescaler;
    if (hz > 0 && next_edge_ == kStopped) {
      next_edge_ = now_ + half_period();
    } else if (hz <= 0) {
      next_edge_ = kStopped;
    }
  }
  void set_latch(std::uint8_t value) { latch_ = value; }
  void set_output_enabled(bool on) { enabled_ = on; }
  // The wave goes this far either side of silence.
  void set_amplitude(int amplitude) { amplitude_ = amplitude; }
  void set_gain(int left_percent, int right_percent) {
    left_percent_ = left_percent;
    right_percent_ = right_percent;
  }
  void reset() {
    latch_ = 0;
    enabled_ = false;
    set_clock(0, 8);
  }

  // `time` is in the machine's clocks into the frame.
  void run_until(StereoSynth& synth, std::uint32_t time) { advance(synth, std::int64_t{time} << kFraction); }
  void end_frame(StereoSynth& synth, std::uint32_t length) {
    const std::int64_t frame = std::int64_t{length} << kFraction;
    advance(synth, frame - 1);
    now_ = 0;
    if (next_edge_ != kStopped) {
      next_edge_ -= frame;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("CDP1863_" + id_, 1, [&] {
      archive.sync("clock_hz", clock_hz_);
      archive.sync("prescaler", prescaler_);
      archive.sync("latch", latch_);
      archive.sync("enabled", enabled_);
      archive.sync("high", high_);
      archive.sync("amplitude", amplitude_);
      archive.sync("left", left_);
      archive.sync("right", right_);
      archive.sync("now", now_);
      archive.sync("next_edge", next_edge_);
    });
  }

private:
  static constexpr int kFraction = 16;
  static constexpr std::int64_t kStopped = -1;

  void advance(StereoSynth& synth, std::int64_t end) {
    while (next_edge_ != kStopped && next_edge_ <= end) {
      high_ = !high_;
      step(synth, static_cast<std::uint32_t>(next_edge_ >> kFraction));
      next_edge_ += half_period();
    }
    now_ = end;
    step(synth, static_cast<std::uint32_t>(end >> kFraction));
  }
  [[nodiscard]] std::int64_t half_period() const {
    const std::int64_t divider = std::int64_t{prescaler_} * (latch_ + 1);
    return ((std::int64_t{machine_hz_} << kFraction) * divider) / clock_hz_;
  }
  void step(StereoSynth& synth, std::uint32_t time) {
    const int level = enabled_ ? (high_ ? amplitude_ : -amplitude_) : 0;
    const int left = level * left_percent_ / 100;
    const int right = level * right_percent_ / 100;
    synth.add_delta(time, left - left_, right - right_);
    left_ = left;
    right_ = right;
  }

  std::string id_;
  int machine_hz_;
  int clock_hz_ = 0;
  int prescaler_ = 8;
  std::uint8_t latch_ = 0;
  bool enabled_ = false;
  bool high_ = false;
  int amplitude_ = 0;
  int left_percent_ = 100;
  int right_percent_ = 100;
  int left_ = 0; // the levels last given to the synth
  int right_ = 0;
  std::int64_t now_ = 0;
  std::int64_t next_edge_ = kStopped;
};

} // namespace vitrine::devices
