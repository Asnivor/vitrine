// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/segaai/tape_receiver.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores::segaai {
namespace {

constexpr int kSampleScale = 256;
constexpr int kFilterBits = 28;
constexpr std::int64_t kFilterOne = std::int64_t{1} << kFilterBits;

// 1 - e^(-2 pi f / rate), what a one-pole filter moves by in a sample. In integers, so that it is the same everywhere.
std::int64_t filter_step(int frequency, int sample_rate) {
  constexpr std::int64_t kTwoPi = 1'686'629'713; // of kFilterOne
  const int highest = sample_rate / 20 * 9;      // near half the rate it does nothing
  const std::int64_t exponent = kTwoPi * std::min(frequency, highest) / sample_rate;
  std::int64_t term = kFilterOne;
  std::int64_t sum = 0;
  constexpr int kTerms = 28;
  for (int power = 1; power <= kTerms; ++power) {
    term = term * exponent / kFilterOne / power;
    sum += power % 2 != 0 ? term : -term;
  }
  return sum;
}

std::int64_t microseconds(std::int64_t tenths, int sample_rate) {
  return tenths * sample_rate * TapeReceiver::kUnit / 10'000'000;
}

} // namespace

TapeReceiver::TapeReceiver(int sample_rate)
    : slow_cell_(microseconds(880, sample_rate)), shortest_(microseconds(625, sample_rate)),
      longest_(microseconds(1176, sample_rate)), fast_filter_(filter_step(20'000, sample_rate)),
      slow_filter_(filter_step(3'000, sample_rate)), half_cell_(microseconds(704, sample_rate)) {}

std::optional<bool> TapeReceiver::feed(int sample) {
  const std::int64_t before = level_;
  const std::int64_t step = half_cell_ > slow_cell_ ? slow_filter_ : fast_filter_;
  level_ += (static_cast<std::int64_t>(sample) * kSampleScale - level_) * step / kFilterOne;
  if ((level_ < 0) == (before < 0)) {
    since_edge_ += kUnit;
    return std::nullopt;
  }
  // The edge was where a line between the two samples crosses the middle.
  const std::int64_t after_edge = level_ * kUnit / (level_ - before);
  const std::int64_t interval = since_edge_ + kUnit - after_edge;
  since_edge_ = after_edge;
  return edge(interval);
}

std::optional<bool> TapeReceiver::edge(std::int64_t interval) {
  // In hundredths of half a cell.
  constexpr std::int64_t kShortHalf = 80;
  constexpr std::int64_t kHalf = 130;
  constexpr std::int64_t kChange = 230;
  constexpr std::int64_t kChangeEnd = 179;
  constexpr std::int64_t kChangeAgain = 260;
  constexpr int kSpeedShare = 64;
  const std::int64_t ratio = interval * 100 / half_cell_;
  std::optional<bool> bit;
  if (!changing_) {
    if (ratio < kHalf) {
      if (ratio > kShortHalf) {
        half_cell_ += (interval - half_cell_) / kSpeedShare;
      }
      if (second_half_) {
        bit = data_bit();
      }
      second_half_ = !second_half_;
    } else if (ratio < kChange) {
      bit = data_bit();
      data_ = !data_;
      changing_ = true;
      second_half_ = true;
    }
  } else if (ratio < kChangeEnd) {
    changing_ = false;
    second_half_ = false;
    bit = data_bit();
  } else if (ratio < kChangeAgain) {
    bit = data_bit();
    data_ = !data_;
  } else {
    changing_ = false;
  }
  follow_speed(interval, ratio);
  return bit;
}

// Which level is a 1 can't be told from the edges, but no character has this many 0s together.
bool TapeReceiver::data_bit() {
  constexpr int kMostZeros = 16;
  const bool bit = data_;
  zeros_ = bit ? 0 : zeros_ + 1;
  if (zeros_ > kMostZeros) {
    data_ = !data_;
    zeros_ = 0;
  }
  return bit;
}

// A tape's leader is a plain tone, and a run of equal intervals gives the speed again.
void TapeReceiver::follow_speed(std::int64_t interval, std::int64_t ratio) {
  constexpr int kEnough = 12;
  const bool agrees = std::abs(interval - last_interval_) * 100 < interval * 6;
  const bool off_speed = std::abs(ratio - 100) > 20;
  if (agrees && off_speed && interval > shortest_ && interval < longest_) {
    ++alike_;
    if (alike_ > kEnough) {
      half_cell_ = interval;
      alike_ = 0;
    }
  } else {
    alike_ = 0;
  }
  last_interval_ = interval;
}

void TapeReceiver::sync_state(emu::StateArchive& archive) {
  archive.section("tape_receiver", 1, [&] {
    archive.sync("half_cell", half_cell_);
    archive.sync("since_edge", since_edge_);
    archive.sync("level", level_);
    archive.sync("last_interval", last_interval_);
    archive.sync("changing", changing_);
    archive.sync("second_half", second_half_);
    archive.sync("data", data_);
    archive.sync("zeros", zeros_);
    archive.sync("alike", alike_);
  });
}

} // namespace vitrine::cores::segaai
