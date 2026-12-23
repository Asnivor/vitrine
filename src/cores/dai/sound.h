// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/i8253/i8253.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::dai {

// The DAI's sound: an 8253's three square waves and a noise, each with a volume of sixteen steps, in stereo. The first
// channel is on the left, the third on the right, the second and the noise on both. The first counter also times the
// paddles.
//
// Times are in the CPU's clock, which the 8253 counts. The mixing resistors are those of the circuit diagram's sheet 7.
class Sound {
public:
  Sound(devices::StereoSynth& synth, int clocks_per_cycle, int frame_cycles)
      : synth_(synth), clocks_per_cycle_(clocks_per_cycle), frame_cycles_(frame_cycles) {}

  void power_on(std::int64_t now);
  // The CPU cycle at which the frame being made starts.
  void begin_frame(std::int64_t start) { frame_start_ = start; }
  void run_to(std::int64_t now);

  void set_volume(int percent);
  // The two volume registers: a channel in each half.
  void write_volumes(int reg, std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t read_counter(int reg, std::int64_t now) {
    run_to(now);
    return counters_.read(reg);
  }
  void write_counter(int reg, std::uint8_t value, std::int64_t now);
  // The first counter's gate: open, or open until a paddle's timer runs out.
  void open_gate(std::int64_t now) { open_gate_until(kNever, now); }
  void open_gate_until(std::int64_t end, std::int64_t now);
  // The noise as the CPU reads it.
  [[nodiscard]] bool random_bit(std::int64_t now) {
    run_to(now);
    return noise_;
  }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kChannels = 3;
  static constexpr int kSources = kChannels + 1; // and the noise
  static constexpr std::int64_t kNever = INT64_MAX;

  void update();

  devices::StereoSynth& synth_;
  const int clocks_per_cycle_;
  const int frame_cycles_;
  devices::I8253 counters_;
  std::int64_t now_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t next_noise_ = 0;
  std::uint32_t noise_register_ = 1;
  bool noise_ = false;
  std::int64_t gate_closes_ = kNever;
  std::array<std::uint8_t, kSources> volumes_{};
  int amplitude_ = 0;
  int left_ = 0; // the levels last given to the synth
  int right_ = 0;
};

} // namespace vitrine::cores::dai
