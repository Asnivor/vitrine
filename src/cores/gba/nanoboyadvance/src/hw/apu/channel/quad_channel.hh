// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/apu/channel/quad_channel.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/integer.hh>
#include <nba/scheduler.hh>

#include "hw/apu/channel/base_channel.hh"

namespace nba::core {

class QuadChannel final : public BaseChannel {
public:
  QuadChannel(Scheduler& scheduler, Scheduler::EventClass event_class);

  void Reset();
  auto GetSample() -> s8 override { return sample; }
  void Generate();
  auto Read (int offset) -> u8;
  void Write(int offset, u8 value);

  void Sync(Archive& archive);

private:
  static constexpr int GetSynthesisIntervalFromFrequency(int frequency) {
    // 128 cycles equals 131072 Hz, the highest possible frequency.
    // We are dividing by eight, because the waveform can change at
    // eight evenly spaced points inside a single cycle, depending on the wave duty.
    return 128 * (2048 - frequency) / 8;
  }

  Scheduler& scheduler;
  Scheduler::EventClass event_class;
  Scheduler::Event* event = nullptr;

  s8 sample = 0;
  int phase = 0;
  int wave_duty = 0;
  bool dac_enable = false;
};

} // namespace nba::core
