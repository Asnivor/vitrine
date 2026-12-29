// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/apu/channel/noise_channel.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/integer.hh>
#include <nba/scheduler.hh>

#include "hw/apu/channel/base_channel.hh"

namespace nba::core {

struct BIAS;

class NoiseChannel : public BaseChannel {
public:
  NoiseChannel(Scheduler& scheduler, BIAS& bias);

  void Reset();
  auto GetSample() -> s8 override { return sample; }
  void Generate();
  auto Read (int offset) -> u8;
  void Write(int offset, u8 value);

  void Sync(Archive& archive);

private:
  static constexpr int GetSynthesisInterval(int ratio, int shift) {
    int interval = 64 << shift;

    if(ratio == 0) {
      interval /= 2;
    } else {
      interval *= ratio;
    }

    return interval;
  }

  u16 lfsr = 0;
  s8 sample = 0;

  Scheduler& scheduler;
  Scheduler::Event* event = nullptr;

  int frequency_shift = 0;
  int frequency_ratio = 0;
  int width = 0;
  bool dac_enable = false;

  BIAS& bias;
  int skip_count = 0;
};

} // namespace nba::core
