// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/sound/tape_sound.h"

#include "devices/storage/tape/formats/wavpack/wavpack_format.h"
#include "media/filesystems/tape/tape_signal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace vitrine::media {
namespace {

constexpr double kTStates = 3'500'000;
constexpr std::size_t kCoarse = 256;
constexpr double kLongest = 600;   // seconds played at once
constexpr double kLoudness = 0.35; // of a made wave: a square one at full height hurts
constexpr std::size_t kMostParts = 5000;

double sample_at(std::span<const std::uint8_t> d, std::size_t i, int bits, bool real) {
  if (real) {
    const float value = std::bit_cast<float>(le32(d, i));
    return std::isfinite(value) ? std::clamp<double>(value, -1, 1) : 0;
  }
  switch (bits) {
  case 8:
    return (d[i] - 128) / 128.0;
  case 16:
    return static_cast<std::int16_t>(le16(d, i)) / 32768.0;
  case 24:
    return static_cast<std::int32_t>(le16(d, i) << 8 | std::uint32_t{d[i + 2]} << 24) / 2147483648.0;
  default:
    return static_cast<std::int32_t>(le32(d, i)) / 2147483648.0;
  }
}

// A Spectrum header's name, or "Data": the ROM's blocks start with what they are and end with a check.
TapeSound::Part named(const SignalPart& part) {
  TapeSound::Part out;
  out.bytes = part.bytes.size();
  if (part.bytes.empty()) {
    out.name = "Pulses";
    return out;
  }
  const auto& b = part.bytes;
  if (part.is_rom_speed() && b.size() >= 2) {
    std::uint8_t sum = 0;
    for (const auto x : b) {
      sum ^= x;
    }
    out.good = sum == 0;
  }
  if (b.size() == 19 && b[0] == 0 && b[1] <= 3) {
    out.name = "Header: ";
    for (std::size_t i = 2; i < 12; ++i) {
      out.name += b[i] >= 0x20 && b[i] < 0x7F ? static_cast<char>(b[i]) : '?';
    }
    out.name.erase(out.name.find_last_not_of(' ') + 1);
  } else {
    out.name = "Data";
  }
  return out;
}

} // namespace

TapeSound::TapeSound(const Medium& medium) {
  const auto* f = medium.format();
  if (f == nullptr || f->kind != Kind::Tape) {
    throw std::runtime_error("only a tape has a sound");
  }
  if (medium.data == nullptr) {
    throw std::runtime_error("the recording is too large to be shown");
  }
  load(f->id, *medium.data);
}

TapeSound::TapeSound(std::string_view format, std::span<const std::uint8_t> image) { load(format, image); }

void TapeSound::load(std::string_view format, std::span<const std::uint8_t> image) {
  const auto blocks = tape_blocks(format, image);
  const auto runs = devices::tape_signal(blocks);
  if (runs.empty()) {
    throw std::runtime_error("Vitrine can't play this kind of tape yet");
  }
  if (devices::is_wavpack(image)) {
    read_wave(devices::wavpack_to_wav(image));
  } else if (devices::is_wav(image)) {
    read_wave(image);
  }
  if (samples_.empty()) {
    double at = 0;
    starts_.reserve(runs.size() + 1);
    for (const auto& r : runs) {
      starts_.push_back(at);
      levels_.push_back(r.level);
      at += static_cast<double>(std::max<std::int64_t>(0, r.tstates)) / kTStates;
    }
    starts_.push_back(at);
    seconds_ = at;
  }
  if (seconds_ <= 0) {
    throw std::runtime_error("there is no sound on it");
  }
  find_parts_of(runs, !is_sound(format));
}

void TapeSound::read_wave(std::span<const std::uint8_t> d) {
  std::size_t at = 12, data = 0, size = 0;
  std::uint32_t kind = 0, channels = 0, rate = 0, bits = 0;
  while (at + 8 <= d.size() && data == 0) {
    const std::size_t length = le32(d, at + 4), body = at + 8;
    const std::string_view id(reinterpret_cast<const char*>(d.data()) + at, 4);
    if (id == "fmt " && length >= 16 && body + 16 <= d.size()) {
      kind = le16(d, body);
      channels = le16(d, body + 2);
      rate = le32(d, body + 4);
      bits = le16(d, body + 14);
      if (kind == 0xFFFE && length >= 26 && body + 26 <= d.size()) {
        kind = le16(d, body + 24);
      }
    } else if (id == "data") {
      data = body;
      size = std::min(length, d.size() - body);
    }
    at = body + length + length % 2;
  }
  const bool real = kind == 3;
  const bool known = real ? bits == 32 : kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
  if (data == 0 || !known || channels == 0 || rate < 1000 || rate > 400'000) {
    return; // then it is shown as its pulses
  }
  const std::size_t each = bits / 8, frame = each * channels;
  const auto frames = size / frame;
  rate_ = static_cast<int>(rate);
  samples_.reserve(frames);
  coarse_.reserve(frames / kCoarse + 1);
  for (std::size_t f = 0; f < frames; ++f) {
    double sum = 0;
    for (std::size_t c = 0; c < channels; ++c) {
      sum += sample_at(d, data + f * frame + c * each, static_cast<int>(bits), real);
    }
    const auto value = static_cast<std::int16_t>(std::lround(std::clamp(sum / channels, -1.0, 1.0) * 32767));
    samples_.push_back(value);
    if (f % kCoarse == 0) {
      coarse_.emplace_back(value, value);
    } else {
      auto& [low, high] = coarse_.back();
      low = std::min(low, value);
      high = std::max(high, value);
    }
  }
  seconds_ = static_cast<double>(samples_.size()) / rate_;
}

void TapeSound::find_parts_of(const std::vector<devices::SignalRun>& runs, bool exact) {
  std::vector<double> times;
  times.reserve(runs.size() + 1);
  double at = 0;
  for (const auto& r : runs) {
    times.push_back(at);
    at += static_cast<double>(std::max<std::int64_t>(0, r.tstates)) / kTStates;
  }
  times.push_back(at);
  for (const auto& p : find_parts(runs, exact)) {
    if (parts_.size() >= kMostParts || p.last <= p.first || p.last >= times.size()) {
      continue;
    }
    auto part = named(p);
    part.start = std::min(times[p.first], seconds_);
    part.end = std::clamp(times[p.last] - static_cast<double>(p.pause) / kTStates, part.start, seconds_);
    if (part.end > part.start) {
      parts_.push_back(std::move(part));
    }
  }
}

std::size_t TapeSound::run_at(double seconds) const {
  const auto it = std::ranges::upper_bound(starts_, seconds);
  const auto n = static_cast<std::size_t>(it - starts_.begin());
  return std::min(n == 0 ? 0 : n - 1, levels_.size() - 1);
}

std::vector<TapeSound::Peak> TapeSound::peaks(double from, double to, std::size_t columns) const {
  std::vector<Peak> out(columns);
  from = std::clamp(from, 0.0, seconds_);
  to = std::clamp(to, from, seconds_);
  if (columns == 0 || to <= from) {
    return out;
  }
  const double each = (to - from) / static_cast<double>(columns);
  for (std::size_t c = 0; c < columns; ++c) {
    const double start = from + each * static_cast<double>(c), end = start + each;
    auto& peak = out[c];
    if (samples_.empty()) {
      const auto first = run_at(start), last = run_at(end);
      bool low = false, high = false;
      for (auto r = first; r <= last && !(low && high); ++r) {
        low = low || !levels_[r];
        high = high || levels_[r];
      }
      peak = {low ? -1.0F : 1.0F, high ? 1.0F : -1.0F};
      continue;
    }
    const auto first = std::min(static_cast<std::size_t>(start * rate_), samples_.size() - 1);
    const auto last = std::clamp(static_cast<std::size_t>(end * rate_), first + 1, samples_.size());
    int low = samples_[first], high = low;
    const bool coarse = last - first > 4 * kCoarse;
    for (auto n = first; n < last; n += coarse ? kCoarse : 1) {
      low = std::min<int>(low, coarse ? coarse_[n / kCoarse].first : samples_[n]);
      high = std::max<int>(high, coarse ? coarse_[n / kCoarse].second : samples_[n]);
    }
    peak = {static_cast<float>(low) / 32768.0F, static_cast<float>(high) / 32768.0F};
  }
  return out;
}

std::vector<std::int16_t> TapeSound::samples(double from, double to) const {
  from = std::clamp(from, 0.0, seconds_);
  to = std::clamp(to, from, std::min(seconds_, from + kLongest));
  const auto count = static_cast<std::size_t>((to - from) * rate_);
  if (!samples_.empty()) {
    const auto first = std::min(static_cast<std::size_t>(from * rate_), samples_.size());
    const auto last = std::min(first + count, samples_.size());
    return {samples_.begin() + static_cast<std::ptrdiff_t>(first),
            samples_.begin() + static_cast<std::ptrdiff_t>(last)};
  }
  // each sample is the mean of the level while it lasts, which keeps the edges where they are
  std::vector<std::int16_t> out(count);
  auto run = run_at(from);
  for (std::size_t n = 0; n < count; ++n) {
    const double start = from + static_cast<double>(n) / rate_, end = start + 1.0 / rate_;
    double sum = 0;
    for (double at = start; at < end && run < levels_.size();) {
      const double stop = std::min(end, starts_[run + 1]);
      sum += std::max(0.0, stop - at) * (levels_[run] ? 1 : -1);
      at = std::max(at, stop);
      if (starts_[run + 1] <= end) {
        ++run;
      } else {
        break;
      }
    }
    out[n] = static_cast<std::int16_t>(std::lround(std::clamp(sum * rate_, -1.0, 1.0) * kLoudness * 32767));
  }
  return out;
}

} // namespace vitrine::media
