// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/Tapes/WavTapeDecoder.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// A tape recording as audio: sliced into pulses with an adaptive threshold (DC tracking, a decaying
// peak and hysteresis), so a real recording's drift and level changes along the tape don't matter.

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <vector>

namespace vitrine::devices {

namespace {

constexpr double kTStatesPerSecond = 3'500'000.0;

double read_sample(std::span<const std::uint8_t> d, std::size_t i, int bits, bool is_float) {
  if (is_float) {
    std::uint32_t raw = d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (static_cast<std::uint32_t>(d[i + 3]) << 24);
    return std::bit_cast<float>(raw);
  }
  switch (bits) {
  case 8: return (d[i] - 128) / 128.0;
  case 16: return static_cast<std::int16_t>(d[i] | (d[i + 1] << 8)) / 32768.0;
  case 24: return static_cast<std::int32_t>((d[i] << 8) | (d[i + 1] << 16) | (static_cast<std::uint32_t>(d[i + 2]) << 24)) / 2147483648.0;
  default:
    return static_cast<std::int32_t>(d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (static_cast<std::uint32_t>(d[i + 3]) << 24)) / 2147483648.0;
  }
}

constexpr int kAllChannels = -1;

// The channel to read, or all of them. A stereo tape may have a program on one track and a voice, music or another
// program on the other: their average is of no use. Two copies of one signal are averaged, however much their levels
// differ, for a drop-out is seldom on both tracks.
template <class Sample>
int data_channel(int channels, std::size_t frames, const Sample& sample) {
  constexpr double kSameSignal = 0.5; // the two tracks' correlation
  const double count = static_cast<double>(std::max<std::size_t>(frames, 1));
  const auto covariance = [&](int a, int b) {
    double sum_a = 0;
    double sum_b = 0;
    double products = 0;
    for (std::size_t f = 0; f < frames; ++f) {
      const double va = sample(f, a);
      const double vb = sample(f, b);
      sum_a += va;
      sum_b += vb;
      products += va * vb;
    }
    return products / count - (sum_a / count) * (sum_b / count);
  };
  std::vector<double> power(static_cast<std::size_t>(channels));
  for (int c = 0; c < channels; ++c) {
    power[static_cast<std::size_t>(c)] = covariance(c, c);
  }
  const auto strongest = std::max_element(power.begin(), power.end());
  const int best = static_cast<int>(strongest - power.begin());
  for (int c = 0; c < channels; ++c) {
    if (c != best && covariance(best, c) <= kSameSignal * std::sqrt(*strongest * power[static_cast<std::size_t>(c)])) {
      return best;
    }
  }
  return kAllChannels;
}

} // namespace

bool is_wav(std::span<const std::uint8_t> data) {
  return data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 && std::memcmp(data.data() + 8, "WAVE", 4) == 0;
}

std::vector<TapeBlock> read_wav(std::span<const std::uint8_t> data, WavReading reading) {
  using namespace tape_detail;
  if (!is_wav(data)) {
    throw TapeFormatError("this is not a WAV file");
  }
  int format = 0, channels = 0, sample_rate = 0, bits = 0;
  std::size_t data_start = 0, data_length = 0;
  bool have_data = false;
  for (std::size_t pos = 12; pos + 8 <= data.size();) {
    const auto id = ascii(data, pos, 4);
    const auto size = int32(data, pos + 4);
    const std::size_t body = pos + 8;
    if (size < 0 || body > data.size()) {
      break;
    }
    if (id == "fmt " && body + 16 <= data.size()) {
      format = word(data, body);
      channels = word(data, body + 2);
      sample_rate = int32(data, body + 4);
      bits = word(data, body + 14);
      // WAVE_FORMAT_EXTENSIBLE: the real format is in its sub-format GUID's first two bytes.
      if (format == 0xFFFE && size >= 26 && body + 26 <= data.size()) {
        format = word(data, body + 24);
      }
    } else if (id == "data") {
      data_start = body;
      data_length = std::min(static_cast<std::size_t>(size), data.size() - body);
      have_data = true;
      break;
    }
    pos = body + static_cast<std::size_t>(size) + static_cast<std::size_t>(size & 1);
  }
  if (!have_data || channels <= 0 || sample_rate <= 0) {
    throw TapeFormatError("the WAV file has no usable format or data");
  }
  const bool is_float = format == 3;
  if (!is_float && format != 1) {
    throw TapeFormatError("unsupported WAV encoding " + std::to_string(format));
  }
  if (is_float ? bits != 32 : (bits != 8 && bits != 16 && bits != 24 && bits != 32)) {
    throw TapeFormatError("unsupported WAV sample size " + std::to_string(bits));
  }
  const auto bytes_per_sample = static_cast<std::size_t>(bits / 8);
  const auto frame_bytes = bytes_per_sample * static_cast<std::size_t>(channels);
  const std::size_t frames = data_length / frame_bytes;
  const double tstates_per_sample = kTStatesPerSecond / sample_rate;
  // DC tracking over ~20 ms (far longer than any tape pulse); the peak decays over ~50 ms.
  const double dc_alpha = 1.0 / (sample_rate * 0.02);
  const double peak_decay = std::exp(-1.0 / (sample_rate * 0.05));

  const auto sample = [&](std::size_t f, int channel) {
    const std::size_t at = data_start + f * frame_bytes + static_cast<std::size_t>(channel) * bytes_per_sample;
    return read_sample(data, at, bits, is_float);
  };
  const auto average = [&](std::size_t f) {
    double sum = 0;
    for (int c = 0; c < channels; ++c) {
      sum += sample(f, c);
    }
    return sum / channels;
  };
  const int only = channels > 1 ? data_channel(channels, frames, sample) : kAllChannels;
  const auto level_at = [&](std::size_t f) { return only == kAllChannels ? average(f) : sample(f, only); };
  const auto back = static_cast<std::size_t>(std::ceil(reading.slope * sample_rate));
  const auto mono = [&](std::size_t f) {
    return back == 0 ? level_at(f) : level_at(f) - level_at(f > back ? f - back : 0);
  };

  // The recording's overall level, so the hysteresis never shrinks to the hiss through a long
  // silent leader.
  double floor = 0;
  {
    double dc0 = 0;
    for (std::size_t f = 0; f < frames; ++f) {
      const double s = mono(f);
      if (f == 0) {
        dc0 = s;
      }
      dc0 += (s - dc0) * dc_alpha;
      floor = std::max(floor, std::abs(s - dc0));
    }
    floor *= reading.overall;
  }

  TapeBlock t;
  t.type = TapeBlockType::WavRecording;
  t.set_block_id(0);
  double dc = 0, peak = 0, since = 0, before = 0;
  bool level = false;
  for (std::size_t f = 0; f < frames; ++f) {
    const double s = mono(f);
    if (f == 0) {
      dc = s;
    }
    dc += (s - dc) * dc_alpha;
    const double v = s - dc;
    const double mag = std::abs(v);
    peak = mag > peak ? mag : peak * peak_decay;
    since += tstates_per_sample;
    // Either side of zero, and never less than the floor.
    const double band = std::max(peak * reading.recent, floor);
    const bool flip = level ? v < -band : v > band;
    if (flip && peak > 1e-4) {
      // Where between the two samples the edge is: at 22 kHz a whole sample is a fifth of many machines' short pulse.
      const double beyond = std::clamp((v - (level ? -band : band)) / (v - before), 0.0, 1.0) * tstates_per_sample;
      t.add_period(static_cast<int>(std::nearbyint(since - beyond)), level);
      level = !level;
      since = beyond;
    }
    before = v;
  }
  // A tenth of a second of silence at the final level.
  t.add_period(static_cast<int>(std::nearbyint(since + kTStatesPerSecond / 10)), level);
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(t));
  return blocks;
}

} // namespace vitrine::devices
