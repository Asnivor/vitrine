// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/apu/apu.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/archive.hh>
#include <nba/scheduler.hh>

#include "hw/apu/channel/quad_channel.hh"
#include "hw/apu/channel/wave_channel.hh"
#include "hw/apu/channel/noise_channel.hh"
#include "hw/apu/channel/fifo.hh"
#include "hw/apu/registers.hh"
#include "hw/dma/dma.hh"

#include "devices/sound/synth/band_limited_synth.h"

namespace nba::core {

struct APU {
  APU(Scheduler& scheduler, DMA& dma);

  void Reset();

  // (Vitrine) Where its samples go, how loud one step of its ten bits is, and when the host's frame began.
  void SetOutput(vitrine::devices::StereoSynth* synth, int step) {
    output = synth;
    output_step = step;
  }
  void BeginFrame(u64 timestamp) { frame_started = timestamp; }
  void OnTimerOverflow(int timer_id, int times);

  void Sync(Archive& archive);

  struct MMIO {
    MMIO(Scheduler& scheduler)
        : psg1(scheduler, Scheduler::EventClass::APU_PSG1_generate)
        , psg2(scheduler, Scheduler::EventClass::APU_PSG2_generate)
        , psg3(scheduler)
        , psg4(scheduler, bias) {
    }

    FIFO fifo[2];

    QuadChannel psg1;
    QuadChannel psg2;
    WaveChannel psg3;
    NoiseChannel psg4;

    SoundControl soundcnt { fifo, psg1, psg2, psg3, psg4 };
    BIAS bias;
  } mmio;

  struct Pipe {
    u32 word = 0;
    int size = 0;
  } fifo_pipe[2];

private:
  void StepMixer();
  void StepSequencer();

  s8 latch[2] {};

  Scheduler& scheduler;
  DMA& dma;

  vitrine::devices::StereoSynth* output = nullptr;
  int output_step = 0;
  u64 frame_started = 0;
  int output_level[2] {}; // what the synth is at
};

} // namespace nba::core
