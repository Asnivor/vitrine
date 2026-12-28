// SPDX-License-Identifier: Zlib AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2004 cisc. All rights reserved. (licenses/d7752-zlib.txt)
// copyright-holders: Angelo Salese
// Derived from: d7752.c by cisc (2004), as in PC6001V's src/device/pd7752.cpp (the synthesis: its tables, start values,
//   filters and interpolation)
// Derived from: MAME @ db241df3f0 src/devices/sound/upd7752.cpp (external message register descriptions)
// This is an altered version: rewritten as a device that runs in the machine's time, one sample at a time.

#include "devices/sound/upd7752/upd7752.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {
enum Register { kParameter = 0, kMode = 2, kCommand = 3 };
constexpr int kExternalMessage = 0xFE, kStop = 0xFF;
constexpr int kSampleRate = 10'000;
constexpr int kLimit = 8191; // the filters' 14 bits
constexpr int kGain = 3;     // the output against the machine's sound chip

constexpr std::int32_t fixed(int value) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(value) << 16); }
constexpr int whole(std::int32_t value) { return value >> 16; }

// A signed field of `bits` bits.
constexpr int signed_field(int value, int bits) {
  const int sign = 1 << (bits - 1);
  return (value & (sign - 1)) - (value & sign);
}

constexpr std::array<int, 16> kAmplitudes{0, 1, 1, 2, 3, 4, 5, 7, 9, 13, 17, 23, 31, 42, 56, 75};

constexpr std::array<int, 128> kResonance{
    11424,  11400,  11377,  11331,  11285,  11265,  11195,  11149,  11082,  11014,  10922,  10830,  10741,
    10629,  10491,  10332,  10172,  9992,   9788,   9560,   9311,   9037,   8721,   8377,   8016,   7631,
    7199,   6720,   6245,   5721,   5197,   4654,   -11245, -11200, -11131, -11064, -10995, -10905, -10813,
    -10700, -10585, -10447, -10291, -10108, -9924,  -9722,  -9470,  -9223,  -8928,  -8609,  -8247,  -7881,
    -7472,  -7019,  -6566,  -6068,  -5545,  -4999,  -4452,  -3902,  -3363,  -2844,  -2316,  -1864,  11585,
    11561,  11561,  11561,  11561,  11540,  11540,  11540,  11515,  11515,  11494,  11470,  11470,  11448,
    11424,  11400,  11377,  11356,  11307,  11285,  11241,  11195,  11149,  11082,  11014,  10943,  10874,
    10784,  10695,  10583,  10468,  10332,  10193,  10013,  9833,   9628,   9399,   9155,   8876,   8584,
    8218,   7857,   7445,   6970,   6472,   5925,   5314,   4654,   3948,   3178,   2312,   1429,   450,
    -543,   -1614,  -2729,  -3883,  -5066,  -6250,  -7404,  -8500,  -9497,  -10359, -11038};

constexpr std::array<int, 64> kDamping{
    8192,  8105,  7989,  7844,  7670,  7424,  7158,  6803,  6370,  5860, 5252, 4579, 3824, 3057, 2307, 1623,
    8193,  8100,  7990,  7844,  7672,  7423,  7158,  6802,  6371,  5857, 5253, 4576, 3825, 3057, 2309, 1617,
    -6739, -6476, -6141, -5738, -5225, -4604, -3872, -2975, -1930, -706, 686,  2224, 3871, 5518, 6992, 8085,
    -6746, -6481, -6140, -5738, -5228, -4602, -3873, -2972, -1931, -705, 685,  2228, 3870, 5516, 6993, 8084};

// Samples a frame, by the mode's three bits: 10 or 20 ms (bit 2), at the normal, slow or fast speed.
constexpr std::array<int, 8> kFrameSamples{100, 120, 80, 100, 200, 240, 160, 200};
} // namespace

void Upd7752::reset() {
  status_ = mode_ = 0;
  request_edge_ = false;
  stop();
}

std::uint8_t Upd7752::read(int port) const { return (port & 3) == kParameter ? status_ : 0xFF; }

void Upd7752::start() {
  constexpr std::array<int, kFormants> kFrequencies{126, 64, 121, 111, 96};
  constexpr std::array<int, kFormants> kBandwidths{9, 4, 9, 9, 11};
  for (std::size_t formant = 0; formant < kFormants; ++formant) {
    current_.frequency[formant] = fixed(kFrequencies[formant]);
    current_.bandwidth[formant] = fixed(kBandwidths[formant]);
    delay_[formant] = {};
  }
  current_.amplitude = 0;
  current_.pitch = fixed(30);
  target_ = current_;
  step_ = {};
  pitch_count_ = 0;
  phase_ = 0;
  samples_ = kFrameSamples[mode_ & 7];
}

void Upd7752::stop() {
  status_ &= static_cast<std::uint8_t>(~kBusy);
  received_ = repeats_ = samples_ = 0;
  ready_ = last_ = speaking_ = false;
}

void Upd7752::request() {
  status_ |= kRequest;
  request_edge_ = true;
}

void Upd7752::write(int port, std::uint8_t value) {
  switch (port & 3) {
  case kMode:
    stop();
    mode_ = value & 7;
    status_ = 0;
    break;
  case kCommand:
    stop();
    status_ = 0;
    if (value == kExternalMessage) {
      status_ = kBusy | kExternal;
      start();
      request();
    } else if (value != kStop) {
      status_ = static_cast<std::uint8_t>(value > 4 ? kError : 0); // 0 to 4: a phrase of the chip's own ROM
    }
    break;
  case kParameter:
    if ((status_ & (kBusy | kRequest)) != (kBusy | kRequest)) {
      return;
    }
    if (received_ == 0 && repeats_ > 0) {
      // The rest of a repeated frame: its filters stay, and only the amplitude and the pitch change.
      std::fill(parameters_.begin() + 1, parameters_.end() - 1, std::uint8_t{0});
      parameters_.back() = value;
      --repeats_;
      ready_ = true;
    } else {
      if (received_ == 0) {
        repeats_ = value >> 3; // N1
        last_ = repeats_ == 0;
      }
      parameters_[static_cast<std::size_t>(received_)] = value;
      if (++received_ == kParameters) {
        received_ = 0;
        repeats_ = std::max(0, repeats_ - 1);
        ready_ = true;
      }
    }
    if (ready_) {
      status_ &= static_cast<std::uint8_t>(~kRequest);
    } else {
      request();
    }
    break;
  default:
    break;
  }
}

// The end of a frame's time: the next one starts, or the message ends.
void Upd7752::frame_boundary() {
  if (last_) {
    stop();
    status_ &= static_cast<std::uint8_t>(~kRequest);
    return;
  }
  if (!ready_) {
    stop();
    status_ = kError; // the computer didn't keep up
    return;
  }
  load_frame();
  ready_ = false;
  request();
}

void Upd7752::load_frame() {
  const int magnify = (parameters_[0] & 4) != 0 ? 1 : 0; // QMAG
  samples_ = kFrameSamples[mode_ & 7];
  if (speaking_) {
    current_ = target_; // what the steps' rounding left out
  }
  speaking_ = true;
  for (std::size_t formant = 0; formant < kFormants; ++formant) {
    const int value = parameters_[formant + 1];
    target_.frequency[formant] = current_.frequency[formant] + fixed(signed_field(value >> 3, 5) * (1 << magnify));
    target_.bandwidth[formant] = current_.bandwidth[formant] + fixed(signed_field(value, 3) * (1 << magnify));
    step_.frequency[formant] = (target_.frequency[formant] - current_.frequency[formant]) / samples_;
    step_.bandwidth[formant] = (target_.bandwidth[formant] - current_.bandwidth[formant]) / samples_;
  }
  target_.amplitude = fixed(parameters_[6] >> 4);
  target_.pitch = current_.pitch + fixed(signed_field(parameters_[6], 3));
  step_.amplitude = (target_.amplitude - current_.amplitude) / samples_;
  step_.pitch = (target_.pitch - current_.pitch) / samples_;
  // VU: pulses or noise; with bit 2 of the last byte, both.
  const bool both = (parameters_[6] & 4) != 0;
  voiced_ = both || (parameters_[0] & 1) != 0;
  noisy_ = both || (parameters_[0] & 1) == 0;
}

int Upd7752::next_sample() {
  const int amplitude = kAmplitudes[static_cast<std::size_t>(whole(current_.amplitude) & 15)];
  int sample = 0;
  const int period = whole(current_.pitch);
  if (pitch_count_ > (period > 0 ? period : 128)) {
    if (voiced_) {
      sample = amplitude * 16 - 1;
    }
    pitch_count_ = 0;
  }
  ++pitch_count_;
  if (noisy_) {
    // The chip's own noise source isn't known: a 17-bit shift register stands in.
    const std::uint32_t bit = (noise_ ^ (noise_ >> 3)) & 1;
    noise_ = (noise_ >> 1) | (bit << 16);
    if (bit != 0) {
      sample += amplitude * 4 - 1;
    }
  }
  for (std::size_t formant = 0; formant < kFormants; ++formant) {
    const int frequency = whole(current_.frequency[formant]);
    const int bandwidth = whole(current_.bandwidth[formant]);
    auto& delay = delay_[formant];
    const int resonance = delay[0] * kResonance[static_cast<std::size_t>(frequency & 0x7F)] / 8192;
    sample += resonance * kResonance[static_cast<std::size_t>((bandwidth * 2 + 1) & 0x7F)] / 8192;
    sample -= delay[1] * kDamping[static_cast<std::size_t>(bandwidth & 0x3F)] / 8192;
    sample = std::clamp(sample, -kLimit - 1, kLimit);
    delay[1] = delay[0];
    delay[0] = sample;
    current_.frequency[formant] += step_.frequency[formant];
    current_.bandwidth[formant] += step_.bandwidth[formant];
  }
  current_.amplitude += step_.amplitude;
  current_.pitch += step_.pitch;
  return sample;
}

void Upd7752::run_to(int time, StereoSynth& synth) {
  if (time <= time_) {
    return;
  }
  if ((status_ & kBusy) == 0) {
    if (level_ != 0) {
      synth.add_delta(static_cast<std::uint32_t>(time_), -level_, -level_);
      level_ = 0;
    }
    time_ = time;
    return;
  }
  phase_ += static_cast<std::int64_t>(time - time_) * kSampleRate;
  time_ = time;
  while (phase_ >= clock_) {
    phase_ -= clock_;
    const int level = speaking_ ? next_sample() * kGain : 0;
    const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(0, time - phase_ / kSampleRate));
    synth.add_delta(at, level - level_, level - level_);
    level_ = level;
    if (--samples_ <= 0) {
      frame_boundary();
      if ((status_ & kBusy) == 0) {
        phase_ = 0;
        return;
      }
    }
  }
}

void Upd7752::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  time_ = 0;
}

void Upd7752::sync_coefficients(emu::StateArchive& archive, Coefficients& coefficients) {
  archive.sync_array("frequency", std::span(coefficients.frequency));
  archive.sync_array("bandwidth", std::span(coefficients.bandwidth));
  archive.sync("amplitude", coefficients.amplitude);
  archive.sync("pitch", coefficients.pitch);
}

void Upd7752::sync_state(emu::StateArchive& archive) {
  archive.section("upd7752", 2, [&] {
    archive.sync("status", status_);
    archive.sync("mode", mode_);
    if (archive.is_reading() && archive.section_version() < 2) {
      // The chip that made no sound.
      std::uint8_t frames = 0, parameter = 0;
      archive.sync("frames", frames);
      archive.sync("parameter", parameter);
      stop();
      status_ = 0;
      return;
    }
    archive.sync("phase", phase_);
    archive.sync("level", level_);
    archive.sync("request_edge", request_edge_);
    archive.sync_array("parameters", std::span(parameters_));
    archive.sync("received", received_);
    archive.sync("repeats", repeats_);
    archive.sync("ready", ready_);
    archive.sync("last", last_);
    archive.sync("samples", samples_);
    archive.sync("speaking", speaking_);
    archive.sync("voiced", voiced_);
    archive.sync("noisy", noisy_);
    sync_coefficients(archive, current_);
    sync_coefficients(archive, target_);
    sync_coefficients(archive, step_);
    for (auto& delay : delay_) {
      archive.sync_array("delay", std::span(delay));
    }
    archive.sync("pitch_count", pitch_count_);
    archive.sync("noise", noise_);
  });
}
} // namespace vitrine::devices
