// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/apu/apu.cc, changed for Vitrine (README.md)

#include <algorithm>

#include "apu.hh"

namespace nba::core {

APU::APU(Scheduler& scheduler, DMA& dma) : mmio(scheduler), scheduler(scheduler), dma(dma) {
  scheduler.Register(Scheduler::EventClass::APU_mixer, this, &APU::StepMixer);
  scheduler.Register(Scheduler::EventClass::APU_sequencer, this, &APU::StepSequencer);
}

void APU::Reset() {
  mmio.fifo[0].Reset();
  mmio.fifo[1].Reset();
  mmio.psg1.Reset();
  mmio.psg2.Reset();
  mmio.psg3.Reset(WaveChannel::ResetWaveRAM::Yes);
  mmio.psg4.Reset();
  mmio.soundcnt.Reset();
  mmio.bias.Reset();
  fifo_pipe[0] = {};
  fifo_pipe[1] = {};

  latch[0] = 0;
  latch[1] = 0;
  scheduler.Add(mmio.bias.GetSampleInterval(), Scheduler::EventClass::APU_mixer);
  scheduler.Add(BaseChannel::s_cycles_per_step, Scheduler::EventClass::APU_sequencer);
}

void APU::OnTimerOverflow(int timer_id, int times) {
  auto const& soundcnt = mmio.soundcnt;

  if(!soundcnt.master_enable) {
    return;
  }

  constexpr DMA::Occasion occasion[2] = { DMA::Occasion::FIFO0, DMA::Occasion::FIFO1 };

  for(int fifo_id = 0; fifo_id < 2; fifo_id++) {
    if(soundcnt.dma[fifo_id].timer_id == timer_id) {
      auto& fifo = mmio.fifo[fifo_id];
      auto& pipe = fifo_pipe[fifo_id];

      if(fifo.Count() <= 3) {
        dma.Request(occasion[fifo_id]);
      }

      if(pipe.size == 0 && fifo.Count() > 0) {
        pipe.word = fifo.ReadWord();
        pipe.size = 4;
      }

      s8 sample = (s8)(u8)pipe.word;

      if(pipe.size > 0) {
        pipe.word >>= 8;
        pipe.size--;
      }

      latch[fifo_id] = sample;
    }
  }
}

void APU::StepMixer() {
  constexpr int psg_volume_tab[4] = { 1, 2, 4, 0 };
  constexpr int dma_volume_tab[2] = { 2, 4 };

  auto& psg = mmio.soundcnt.psg;
  auto& dma = mmio.soundcnt.dma;

  auto psg_volume = psg_volume_tab[psg.volume];

  int sample[2] { 0, 0 };

  if(mmio.soundcnt.master_enable) {
    for(int channel = 0; channel < 2; channel++) {
      int psg_sample = 0;

      if(psg.enable[channel][0]) psg_sample += mmio.psg1.GetSample();
      if(psg.enable[channel][1]) psg_sample += mmio.psg2.GetSample();
      if(psg.enable[channel][2]) psg_sample += mmio.psg3.GetSample();
      if(psg.enable[channel][3]) psg_sample += mmio.psg4.GetSample();

      sample[channel] += psg_sample * psg_volume * (psg.master[channel] + 1) >> 5;

      for(int fifo = 0; fifo < 2; fifo++) {
        if(dma[fifo].enable[channel]) {
          sample[channel] += latch[fifo] * dma_volume_tab[dma[fifo].volume];
        }
      }

      sample[channel] += mmio.bias.level;
      sample[channel]  = std::clamp(sample[channel], 0, 0x3FF);
      sample[channel] -= 0x200;
    }
  }

  // (Vitrine) Steps of the output go to the host's synth, which limits their band.
  if(output != nullptr) {
    const int left  = sample[0] * output_step;
    const int right = sample[1] * output_step;
    output->add_delta(u32(scheduler.GetTimestampNow() - frame_started), left - output_level[0], right - output_level[1]);
    output_level[0] = left;
    output_level[1] = right;
  }

  const int sample_interval = mmio.bias.GetSampleInterval();
  const int cycles = sample_interval - (scheduler.GetTimestampNow() & (sample_interval - 1));

  scheduler.Add(cycles, Scheduler::EventClass::APU_mixer);
}

void APU::StepSequencer() {
  mmio.psg1.Tick();
  mmio.psg2.Tick();
  mmio.psg3.Tick();
  mmio.psg4.Tick();

  scheduler.Add(BaseChannel::s_cycles_per_step, Scheduler::EventClass::APU_sequencer);
}

} // namespace nba::core
