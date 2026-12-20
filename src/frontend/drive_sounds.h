// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <filesystem>
#include <numbers>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace vitrine::frontend {

// Disk drive sounds (backlog 8): the motor spinning up, running and spinning down, the head
// stepping (and knocking against its stop: bump.wav, the 1541's), and a disk going in and coming
// out (insert.wav, eject.wav, where the mechanism has them), from recordings of the real
// mechanism (sounds/<kind>/). They are mixed into the sound the
// user hears, after the machine's own audio and outside emulation, so movies, savestates and video
// dumps are untouched. The drive state comes from the core's DriveActivity service, once a frame.
class DriveSounds {
public:
  explicit DriveSounds(std::filesystem::path sounds_dir);

  // One emulated frame: adds the drives' sounds to `frame` (interleaved stereo s16) at `volume`
  // (0 to 1). An empty `frame` keeps up with the drives without making a sound (fast-forward,
  // rewind), so their steps don't all click at once afterwards. motor false: the head alone (some
  // games leave the motor running throughout).
  void frame(std::span<std::int16_t> frame, std::span<const emu::DriveActivity::Drive> drives, float volume,
             bool motor = true);
  // A different machine: forget what the drives were doing.
  void reset();

private:
  struct Samples {
    std::vector<std::int16_t> motor_start, motor_loop, motor_stop, step;  // mono, 48 kHz
    std::vector<std::int16_t> bump;          // the head against its stop (the 1541's), else the step
    std::vector<std::int16_t> insert, eject; // a disk going in and coming out; empty: silent
    bool loaded = false;
  };
  struct Voice {
    const std::vector<std::int16_t>* samples = nullptr;
    std::size_t pos = 0;
    std::int64_t delay = 0;  // sample frames before it starts
    bool loop = false;
    int fade = 0;            // > 0: fading out over this many more sample frames
    std::size_t drive = 0;
    bool motor = false;      // the motor loop (stopped when the motor stops)
    float level = 1.0f;      // the motor sits below the head steps
    bool head = false;       // a head step (the rest are the motor's sounds)
    std::size_t limit = 0;   // > 0: stop after this many sample frames (a step cut short by the next one)
  };
  // A 2nd-order Butterworth high-pass (RBJ cookbook) on the drive sounds alone: the recording is
  // bass heavy, and the machine's own sound is left as it is.
  struct HighPass {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    HighPass(float cutoff_hz, float rate_hz);
    float operator()(float x);
    void clear() { x1 = x2 = y1 = y2 = 0; }
  };
  struct DriveSeen {
    bool known = false;
    bool motor = false;
    std::uint64_t steps = 0;
    std::uint64_t bumps = 0;
    bool disk = false;
  };

  const Samples& samples(const std::string& kind);

  std::filesystem::path dir_;
  std::map<std::string, Samples> sets_;
  std::vector<DriveSeen> seen_;
  std::vector<Voice> voices_;
  std::vector<float> bus_;  // one frame of the drive sounds, mono, before the high-pass
  HighPass low_cut_;
};

} // namespace vitrine::frontend
