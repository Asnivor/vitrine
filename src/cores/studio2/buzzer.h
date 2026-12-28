// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::studio2 {

// The Studio II's sound: a 555 timer that Q lets run, and a loudspeaker behind a capacitor of 4.7 uF, which passes
// little more than the wave's edges.
//
// Q reaches the timer through 4.7K and 2.2 uF, so a note begins about 2 ms late and goes on for some 20 ms after Q has
// fallen. The same voltage leans on the timer's control pin through a diode and 10 uF, so the pitch falls a little
// while the note begins and rises again as it ends.
//
// The parts and the timer's output stage are those of MAME's netlist (src/mame/rca/nl_studio2.cpp, CC0-1.0, Curt
// Coder); the sums are ours, in whole numbers so that every machine gets the same ones. Voltages are fractions of the 5
// V supply, in 2^24ths.
class Buzzer {
public:
  static constexpr int kStepClocks = 8; // a machine cycle

  // The CPU's Q. A machine switched off and on only lets go of it: the capacitors empty as they would.
  void set_q(bool level) { q_ = level; }

  // One machine cycle, `time` clocks into the frame. `amplitude` is what the loudest edge comes to.
  void step(devices::StereoSynth& synth, std::uint32_t time, int amplitude) {
    const std::int32_t node = node_;
    const std::int32_t control = control_;
    const std::int32_t through = std::max<std::int32_t>(node_ - control_ - kDiodeDrop, 0);
    node_ += part((q_ ? kSupply : 0) - node, 461) - part(through, 21'664);
    control_ += part(through, 4'766) - part(control - kControlRest, 143);
    const bool running = node_ >= kResetLevel;
    if (!running && !high_ && timing_ == 0 && output_ == 0) {
      return;
    }

    int left = kStepClocks;
    bool high = high_ && running;
    if (running) {
      left = run_timer(high);
    } else {
      timing_ -= rounded_up(timing_, kFall);
    }
    if (high != high_) {
      // the capacitor holds its charge, and the loudspeaker jumps
      high_ = high;
      emit(synth, time + static_cast<std::uint32_t>(kStepClocks - left), amplitude);
    }
    if (high_) {
      output_ += part(kHighOutput - output_, 6'852);
    } else {
      output_ -= output_ < 1'024 ? output_ : part(output_, 53'374);
    }
    emit(synth, time + static_cast<std::uint32_t>(kStepClocks - 1), amplitude);
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("buzzer", 1, [&] {
      archive.sync("q", q_);
      archive.sync("high", high_);
      archive.sync("node", node_);
      archive.sync("control", control_);
      archive.sync("timing", timing_);
      archive.sync("output", output_);
      archive.sync("level", level_);
    });
  }

private:
  static constexpr std::int32_t kSupply = 1 << 24;
  static constexpr std::int32_t kControlRest = kSupply / 3 * 2;
  static constexpr std::int32_t kDiodeDrop = kSupply * 6 / 50;   // 0.6 V
  static constexpr std::int32_t kResetLevel = kSupply * 7 / 50;  // 0.7 V, and the timer runs
  static constexpr std::int32_t kHighOutput = kSupply * 39 / 50; // from 0.1 V, which is where a low output leaves it
  static constexpr int kRise = 3'079;                            // through 390K and 470K
  static constexpr int kFall = 5'634;                            // through the 470K

  // What a machine cycle moves of a difference, whose time constant is 2^20 / `rate` cycles.
  static constexpr std::int32_t part(std::int32_t difference, int rate) {
    return static_cast<std::int32_t>((std::int64_t{difference} * rate) >> 20);
  }
  static constexpr std::int32_t rounded_up(std::int32_t value, int rate) {
    return value == 0 ? 0 : std::min(value, part(value, rate) + 1);
  }

  // The 1.8 nF, up to the control voltage and down to half of it. Returns the clocks left of the cycle after a turn.
  int run_timer(bool& high) {
    const std::int32_t before = timing_;
    const std::int32_t turn = high_ ? control_ : control_ / 2;
    if (!high_ && before <= turn) { // it has just begun, from nothing
      high = true;
      timing_ += part(kSupply - before, kRise);
      return kStepClocks;
    }
    const std::int32_t change = high_ ? part(kSupply - before, kRise) : -rounded_up(before, kFall);
    timing_ = before + change;
    if (high_ ? timing_ < turn : timing_ > turn) {
      return kStepClocks;
    }
    const auto used = static_cast<int>(std::int64_t{turn - before} * kStepClocks / change);
    const int left = kStepClocks - std::clamp(used, 0, kStepClocks);
    high = !high_;
    const std::int32_t rest = high ? part(kSupply - turn, kRise) : -rounded_up(turn, kFall);
    timing_ = turn + rest * left / kStepClocks;
    return left;
  }

  void emit(devices::StereoSynth& synth, std::uint32_t time, int amplitude) {
    // 8 ohms of 148 while the timer drives it up, of 19 while it pulls it down; 1.65 V is full
    constexpr std::int64_t kUp = 8 * 1'000 / 148;
    constexpr std::int64_t kDown = 8 * 1'000 / 19;
    constexpr std::int64_t kFull = std::int64_t{kSupply} * 1'000 * 33 / 100;
    const std::int64_t volts = high_ ? kUp * (kHighOutput - output_) : -kDown * output_;
    const auto level = static_cast<int>(volts * amplitude / kFull);
    if (level != level_) {
      synth.add_delta(time, level - level_, level - level_);
      level_ = level;
    }
  }

  bool q_ = false;
  bool high_ = false;     // the timer's output
  std::int32_t node_ = 0; // the 2.2 uF, on the timer's reset pin
  std::int32_t control_ = kControlRest;
  std::int32_t timing_ = 0; // the 1.8 nF
  std::int32_t output_ = 0; // the loudspeaker's capacitor
  int level_ = 0;           // what the synth was last told
};

} // namespace vitrine::cores::studio2
