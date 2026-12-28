// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdicdic.cpp (the decoder), Copyright (c) Ryan Holtz, Vincent Halver

#include "devices/sound/xa_adpcm/xa_adpcm.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::int16_t clamp_sample(std::int64_t value) {
  return static_cast<std::int16_t>(std::clamp<std::int64_t>(value, -32'768, 32'767));
}

} // namespace

// Each sample is a step from what the last two foretell.
void XaAdpcm::decode_unit(std::size_t side, std::uint8_t parameter, std::array<std::int16_t, kUnitSamples>& samples) {
  constexpr std::array<std::array<int, 2>, 4> kFilters = {{{0, 0}, {240, 0}, {460, -208}, {392, -220}}};
  const auto& filter = kFilters[parameter >> 4 & 3];
  const int range = std::min(parameter & 0xF, 12);
  auto& last = last_[side];
  for (std::int16_t& sample : samples) {
    const int foretold = (filter[0] * last[0] + filter[1] * last[1] + 128) >> 8;
    sample = clamp_sample((sample >> range) + foretold);
    last = {sample, last[0]};
  }
}

// The recording has its treble raised, by 50 and 15 microseconds: y = g(x - z x') + p y', in 65536ths.
void XaAdpcm::take_emphasis_away(std::size_t side, bool half_rate, std::span<std::int16_t> samples) {
  struct Filter {
    std::int64_t gain, zero, pole;
  };
  constexpr Filter kFull = {31'130, 4203, 38'610};
  constexpr Filter kHalf = {40'264, -2526, 22'746};
  const Filter& filter = half_rate ? kHalf : kFull;
  Emphasis& state = emphasis_[side];
  for (std::int16_t& sample : samples) {
    const std::int32_t in = sample;
    const std::int64_t sum =
        filter.gain * in * 256 - filter.zero * state.in * 256 + filter.pole * std::int64_t{state.out};
    state = {in, static_cast<std::int32_t>(sum >> 16)};
    sample = clamp_sample(state.out >> 8);
  }
}

void XaAdpcm::decode(Coding coding, std::span<const std::uint8_t, kSectorBytes> data, std::vector<Sample>& out) {
  constexpr std::size_t kGroup = 128;
  constexpr std::size_t kHeader = 16;
  if (!coding.is_known()) {
    return;
  }
  const bool wide = coding.eight_bits();
  const std::size_t units = wide ? 4 : 8;
  for (auto& side : sides_) {
    side.clear();
  }
  for (std::size_t at = 0; at < kSectorBytes; at += kGroup) {
    const auto group = data.subspan(at, kGroup);
    for (std::size_t unit = 0; unit < units; ++unit) {
      // The parameters are there twice, in fours.
      const std::uint8_t parameter = group[4 + unit + (unit >= 4 ? 4 : 0)];
      const std::size_t column = kHeader + (wide ? unit : unit / 2);
      std::array<std::int16_t, kUnitSamples> samples{};
      for (std::size_t index = 0; index < kUnitSamples; ++index) {
        const unsigned value = group[column + index * 4];
        const unsigned upper = wide ? value << 8 : (unit % 2 != 0 ? value >> 4 : value & 15) << 12;
        samples[index] = static_cast<std::int16_t>(static_cast<std::uint16_t>(upper));
      }
      const std::size_t side = coding.stereo() ? unit % 2 : 0;
      decode_unit(side, parameter, samples);
      sides_[side].insert(sides_[side].end(), samples.begin(), samples.end());
    }
  }
  if (coding.emphasis()) {
    for (std::size_t side = 0; side < (coding.stereo() ? 2U : 1U); ++side) {
      take_emphasis_away(side, coding.half_rate(), sides_[side]);
    }
  }
  const auto& left = sides_[0];
  const auto& right = sides_[coding.stereo() ? 1 : 0];
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (coding.half_rate()) { // one between each two
      const std::size_t before = index != 0 ? index - 1 : 0;
      out.push_back({static_cast<std::int16_t>((left[before] + left[index]) >> 1),
                     static_cast<std::int16_t>((right[before] + right[index]) >> 1)});
    }
    out.push_back({left[index], right[index]});
  }
}

void XaAdpcm::sync_state(emu::StateArchive& archive) {
  archive.section("xa_adpcm", 1, [&] {
    for (std::size_t side = 0; side < last_.size(); ++side) {
      archive.sync_array("last", std::span(last_[side]));
      archive.sync("emphasis_in", emphasis_[side].in);
      archive.sync("emphasis_out", emphasis_[side].out);
    }
  });
}

} // namespace vitrine::devices
