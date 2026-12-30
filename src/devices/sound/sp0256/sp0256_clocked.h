// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/sp0256/sp0256.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// An SP0256 on a machine's bus (README.md): the chip run on its own clock against the CPU's cycles, each output
// sample stepped into the machine's stereo synth at the cycle it falls, and an allophone written to an idle chip
// taken after the latch's short delay. The machine decodes its ports and lays out its status byte.
class Sp0256Clocked {
public:
  // Chip clocks from an idle chip's write to its taking the allophone. The CPC's SSA-1 detection in Roland in
  // Space and World Pool reads LRQ busy one instruction after the write and ready some 30 us later.
  static constexpr int kLatchClocks = 32;

  Sp0256Clocked(std::vector<std::uint8_t> rom, std::int64_t chip_hz, std::int64_t cpu_hz)
      : Sp0256Clocked(std::move(rom), Sp0256::Wiring{}, chip_hz, cpu_hz) {}
  Sp0256Clocked(std::vector<std::uint8_t> rom, Sp0256::Wiring wiring, std::int64_t chip_hz, std::int64_t cpu_hz)
      : chip_(std::move(rom), wiring), chip_hz_(chip_hz), cpu_hz_(cpu_hz) {}

  // `cycle`: CPU cycles into the frame.
  void write(std::uint8_t value, int cycle, StereoSynth& out) {
    run_to(cycle, out);
    const bool idle = chip_.idle() && chip_.load_request();
    chip_.write(value);
    if (idle) {
      latch_delay_ = static_cast<int>(kLatchClocks * cpu_hz_ / chip_hz_);
    }
  }
  // The SPB640's side, for a board with one.
  void write_buffer(std::uint16_t word, int cycle, StereoSynth& out) {
    run_to(cycle, out);
    chip_.write_buffer(word);
  }
  // The chip as it stands at `cycle`.
  const Sp0256& at(int cycle, StereoSynth& out) {
    run_to(cycle, out);
    return chip_;
  }
  // A new chip clock from `cycle` on (the Currah MicroSpeech's intonation); set_clock_now from a state's load.
  void set_clock(std::int64_t chip_hz, int cycle, StereoSynth& out) {
    run_to(cycle, out);
    chip_hz_ = chip_hz;
  }
  void set_clock_now(std::int64_t chip_hz) { chip_hz_ = chip_hz; }
  // The chip as it was last run (no running: for a peek).
  [[nodiscard]] const Sp0256& chip() const { return chip_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return chip_.rom(); }
  void end_frame(int frame_cycles, StereoSynth& out) {
    run_to(frame_cycles, out);
    cycle_ = 0;
  }
  void reset() {
    chip_.reset();
    phase_ = 0;
    latch_delay_ = -1;
  }
  // (no section of its own: the machine's holds these, in the CPC's order)
  void sync_fields(emu::StateArchive& ar) {
    ar.sync("cycle", cycle_);
    ar.sync("phase", phase_);
    ar.sync("level", level_);
    ar.sync("latch_delay", latch_delay_);
    chip_.sync_state(ar);
  }

private:
  void run_to(int cycle, StereoSynth& out) {
    if (cycle <= cycle_) {
      return;
    }
    // one sample every kClockDivider chip clocks
    const std::int64_t per_sample = static_cast<std::int64_t>(Sp0256::kClockDivider) * cpu_hz_;
    for (int c = cycle_; c < cycle; ++c) {
      if (latch_delay_ >= 0 && latch_delay_-- == 0) {
        chip_.take_allophone();
      }
      phase_ += chip_hz_;
      if (phase_ < per_sample) {
        continue;
      }
      phase_ -= per_sample;
      const int level = chip_.sample() / 3;
      if (level != level_) {
        out.add_delta(static_cast<std::uint32_t>(c), level - level_, level - level_);
        level_ = level;
      }
    }
    cycle_ = cycle;
  }

  Sp0256 chip_;
  std::int64_t chip_hz_, cpu_hz_;
  int cycle_ = 0;
  std::int64_t phase_ = 0;
  int level_ = 0;
  int latch_delay_ = -1;
};

} // namespace vitrine::devices
