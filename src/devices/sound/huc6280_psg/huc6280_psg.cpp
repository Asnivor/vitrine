// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/sound/c6280.cpp (the noise taps), BSD-3-Clause,
// licenses/MAME-pcengine-BSD-3-Clause.txt
#include "devices/sound/huc6280_psg/huc6280_psg.h"

#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {
namespace {
constexpr int kWaveClock = 6; // master / 3 / 2
constexpr int kEnable = 0x80, kDirect = 0x40, kNoise = 0x80, kResetLfo = 0x80;

// Hudson PSG manual P8-10. AL counts 1.5 dB steps, each balance nibble counts
// 3 dB steps. Gains in Q8 leave room for disc audio in the final mix.
constexpr int kGain[] = {49152, 41356, 34797, 29278, 24634, 20727, 17440, 14674, 12346, 10388, 8741,
                         7354,  6188,  5206,  4381,  3686,  3101,  2609,  2196,  1847,  1554,  1308,
                         1100,  926,   779,   655,   551,   464,   390,   329,   276};

// Up to this frequency a wave repeats at 37 kHz or more, above hearing and what the output can carry. Games leave the
// channels they don't use at 1. Only such a wave's average is heard.
constexpr int kInaudible = 3;

int level(int sample, int amplitude, int master, int balance) {
  int loss = 31 - amplitude + 2 * (30 - master - balance);
  if (amplitude == 0 || master == 0 || balance == 0 || loss > 30) {
    return 0;
  }
  return (sample - 16) * kGain[loss] / 256;
}
} // namespace

int HuC6280Psg::period(int index) const {
  const auto& channel = channels_[index];
  if ((channel.control & kEnable) == 0) {
    return 0;
  }
  if ((channel.noise & kNoise) != 0) {
    // P8-9 specifies the complement of NF. Zero is undefined.
    return kWaveClock * std::max(1, 64 * (31 - (channel.noise & 31)));
  }
  if ((channel.control & kDirect) != 0) {
    return 0;
  }
  int frequency = channel.frequency;
  int multiplier = 1;
  int depth = lfo_control_ & 3;
  if (depth != 0 && (channels_[0].control & channels_[1].control & kEnable) != 0) {
    if (index == 0) {
      constexpr int kScale[] = {0, 1, 4, 16};
      frequency = (frequency + kScale[depth] * (channels_[1].sample - 16)) & 4095;
    }
    if (index == 1) {
      if ((lfo_control_ & kResetLfo) != 0) {
        return 0;
      }
      multiplier = lfo_rate_ == 0 ? 256 : lfo_rate_;
    }
  }
  return kWaveClock * multiplier * (frequency == 0 ? 4096 : frequency);
}

bool HuC6280Psg::inaudible(int index) const {
  const auto& channel = channels_[index];
  if ((channel.control & (kEnable | kDirect)) != kEnable || (channel.noise & kNoise) != 0 || channel.frequency < 1 ||
      channel.frequency > kInaudible) {
    return false;
  }
  return index > 1 || (lfo_control_ & 3) == 0 || (channels_[0].control & channels_[1].control & kEnable) == 0;
}

void HuC6280Psg::clock(int index) {
  auto& channel = channels_[index];
  if ((channel.noise & kNoise) != 0) {
    // The manual only gives the noise rate. Feedback taps 0,1,11,12,17
    // are the 18-bit polynomial documented by MAME's c6280.cpp.
    auto feedback = std::popcount(channel.shift & 0x21803u) & 1;
    channel.shift = (channel.shift >> 1) | (static_cast<std::uint32_t>(feedback) << 17);
  } else {
    channel.position = (channel.position + 1) & 31;
    channel.sample = channel.wave[channel.position];
  }
}

void HuC6280Psg::output(int index, StereoSynth& synth) {
  auto& channel = channels_[index];
  int sample = channel.sample;
  if ((channel.noise & kNoise) != 0) {
    sample = (channel.shift & 1) != 0 ? 31 : 0;
  }
  int amplitude = (channel.control & kEnable) != 0 ? channel.control & 31 : 0;
  int left = 0, right = 0;
  if (inaudible(index)) {
    for (const int part : channel.wave) {
      left += level(part, amplitude, master_ >> 4, channel.balance >> 4);
      right += level(part, amplitude, master_ & 15, channel.balance & 15);
    }
    constexpr int kSteps = 32;
    left = left / kSteps * gain_ / 256;
    right = right / kSteps * gain_ / 256;
  } else {
    left = level(sample, amplitude, master_ >> 4, channel.balance >> 4) * gain_ / 256;
    right = level(sample, amplitude, master_ & 15, channel.balance & 15) * gain_ / 256;
  }
  if (left != channel.left || right != channel.right) {
    synth.add_delta(static_cast<std::uint32_t>(time_), left - channel.left, right - channel.right);
    channel.left = left;
    channel.right = right;
  }
}

// Advance to the next oscillator edge, keeping the modulation source ahead
// of the carrier when their counters expire on the same clock.
void HuC6280Psg::run_to(int target, StereoSynth& synth) {
  std::array<bool, 6> skipped{};
  for (int i = 0; i < 6; ++i) { // an inaudible wave only turns to where it will be
    auto& channel = channels_[i];
    skipped[i] = channel.remaining == 0 || inaudible(i);
    if (channel.remaining == 0 || !skipped[i] || time_ >= target) {
      continue;
    }
    channel.remaining -= target - time_;
    if (channel.remaining <= 0) {
      const int length = period(i), steps = -channel.remaining / length + 1;
      channel.remaining += steps * length;
      channel.position = (channel.position + steps) & 31;
      channel.sample = channel.wave[channel.position];
    }
  }
  while (time_ < target) {
    int step = target - time_;
    for (int i = 0; i < 6; ++i) {
      if (!skipped[i]) {
        step = std::min(step, channels_[i].remaining);
      }
    }
    time_ += step;
    for (int i = 5; i >= 0; --i) {
      auto& channel = channels_[i];
      if (skipped[i]) {
        continue;
      }
      channel.remaining -= step;
      if (channel.remaining == 0) {
        clock(i);
        channel.remaining = period(i);
        output(i, synth);
      }
    }
  }
}

void HuC6280Psg::write(int port, std::uint8_t value, StereoSynth& synth) {
  int reg = port & 15;
  if (reg == 0) {
    selected_ = value & 7;
    return;
  }
  if (reg == 1) {
    master_ = value;
    for (int i = 0; i < 6; ++i) {
      output(i, synth);
    }
    return;
  }
  if (reg == 8 || reg == 9) {
    if (reg == 8) {
      lfo_rate_ = value;
    } else {
      lfo_control_ = value;
      if ((value & kResetLfo) != 0) {
        channels_[1].position = 0;
        channels_[1].sample = channels_[1].wave[0];
        output(1, synth);
      }
    }
    channels_[1].remaining = period(1);
    channels_[0].remaining = period(0);
    output(0, synth); // whether a wave can be heard depends on the LFO
    output(1, synth);
    return;
  }
  if (selected_ >= 6) {
    return;
  }
  auto& channel = channels_[selected_];
  switch (reg) {
  case 2:
    channel.frequency = (channel.frequency & 0xf00) | value;
    break;
  case 3:
    channel.frequency = (channel.frequency & 255) | ((value & 15) << 8);
    break;
  case 4: {
    int changed = channel.control ^ value;
    channel.control = value;
    if ((value & kDirect) != 0) {
      channel.position = 0;
    } else if ((changed & (kEnable | kDirect)) != 0) {
      channel.sample = channel.wave[channel.position];
    }
    if ((changed & (kEnable | kDirect)) != 0) {
      channel.remaining = period(selected_);
      if (selected_ < 2 && (lfo_control_ & 3) != 0) {
        channels_[1 - selected_].remaining = period(1 - selected_);
        output(1 - selected_, synth);
      }
    }
    break;
  }
  case 5:
    channel.balance = value;
    break;
  case 6:
    if ((channel.control & kDirect) != 0) {
      channel.sample = value & 31;
    } else if ((channel.control & kEnable) == 0) {
      channel.wave[channel.position] = value & 31;
      channel.position = (channel.position + 1) & 31;
    }
    break;
  case 7:
    if (selected_ < 4) {
      return;
    }
    channel.noise = value;
    break;
  default:
    return;
  }
  if (reg == 2 || reg == 3 || reg == 7) {
    channel.remaining = period(selected_);
  }
  output(selected_, synth);
}
} // namespace vitrine::devices
