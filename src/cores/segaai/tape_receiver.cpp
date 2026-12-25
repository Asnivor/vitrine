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

// Half a cell, as positions and ratios count it.
constexpr std::int64_t kOne = 1024;

constexpr std::int64_t halves(std::int64_t hundredths) {
  return hundredths * kOne / 100;
}

std::int64_t microseconds(std::int64_t tenths, int sample_rate) {
  return tenths * sample_rate * TapeReceiver::kUnit / 10'000'000;
}

} // namespace

TapeReceiver::TapeReceiver(int sample_rate)
    : slow_cell_(microseconds(880, sample_rate)), shortest_(microseconds(625, sample_rate)),
      longest_(microseconds(1176, sample_rate)), fast_filter_(filter_step(20'000, sample_rate)),
      slow_filter_(filter_step(3'000, sample_rate)), half_cell_(microseconds(704, sample_rate)),
      change_start_(halves(150)) {}

std::optional<bool> TapeReceiver::feed(int sample) {
  constexpr std::int64_t kFade = 64; // samples
  const std::int64_t before = level_;
  const std::int64_t step = half_cell_ > slow_cell_ ? slow_filter_ : fast_filter_;
  level_ += (static_cast<std::int64_t>(sample) * kSampleScale - level_) * step / kFilterOne;
  const std::int64_t size = std::abs(level_);
  loudness_ = std::max(size, loudness_ - loudness_ / kFade);
  since_edge_ += kUnit;
  since_cross_ += kUnit;
  if ((level_ < 0) != (before < 0)) {
    // Where a line between the two samples crosses the middle.
    since_cross_ = level_ * kUnit / (level_ - before);
  }
  // Three tenths of the loudness past the middle, and the crossing was an edge.
  if ((level_ < 0) != below_ && size * 10 > loudness_ * 3) {
    below_ = level_ < 0;
    const std::int64_t interval = since_edge_ - since_cross_;
    since_edge_ = since_cross_;
    edge(interval, !below_);
  }
  if (waiting_count_ == 0) {
    return std::nullopt;
  }
  const bool bit = (waiting_ & 1) != 0;
  waiting_ >>= 1;
  --waiting_count_;
  return bit;
}

void TapeReceiver::edge(std::int64_t interval, bool rising) {
  constexpr std::int64_t kLongest = halves(270);
  constexpr std::int64_t kLongestTwo = halves(360);
  constexpr int kLeader = 20;
  constexpr int kMostDoubts = 2;
  const std::int64_t ratio = std::min(interval * kOne / half_cell_, 100 * kOne);
  const bool ended = just_ended_;
  just_ended_ = false;
  // A change can't begin where a cell does.
  if (!changing_ && !at_middle_ && ratio >= (kOne + change_start_) / 2) {
    if (ended && ratio < kLongest) {
      // So the last one hadn't ended.
      changing_ = true;
      turn(!rising);
    } else if (!ended && ratio < kLongestTwo && halves_ <= kLeader && doubts_ < kMostDoubts) {
      // So the edge before this one was the beginning, and early. In a leader, or time after time, it is this one's
      // place that is wrong.
      ++doubts_;
      begin_change(last_ratio_, !rising);
    }
  }
  if (changing_) {
    in_change(ratio, rising);
  } else {
    between_changes(interval, ratio, rising);
  }
  last_ratio_ = ratio;
  follow_speed(interval, ratio);
}

void TapeReceiver::between_changes(std::int64_t interval, std::int64_t ratio, bool rising) {
  constexpr std::int64_t kSpeedShare = 64;
  constexpr std::int64_t kLearningShare = 8;
  constexpr std::int64_t kLongest = halves(240);
  constexpr int kLeader = 20;
  if (ratio < (kOne + change_start_) / 2) {
    ++halves_;
    if (ratio > halves(80) && ratio < halves(120)) {
      half_cell_ += (interval - half_cell_) / kSpeedShare;
    }
    if (at_middle_) {
      emit_bit();
    }
    at_middle_ = !at_middle_;
  } else if (ratio < kLongest) {
    if (halves_ > kLeader) {
      // The first change after the leader's 1s is to a 0.
      zero_known_ = true;
      zero_rises_ = rising;
      data_ = true;
    }
    if (at_middle_) {
      doubts_ = 0;
      if (last_ratio_ < halves(115)) {
        change_start_ += (std::clamp(ratio, halves(125), halves(200)) - change_start_) / kLearningShare;
      }
    }
    emit_bit();
    begin_change(ratio, rising);
  }
}

void TapeReceiver::begin_change(std::int64_t position, bool rising) {
  changing_ = true;
  at_middle_ = true;
  position_ = position;
  change_edges_ = 1;
  halves_ = 0;
  turn(rising);
}

void TapeReceiver::in_change(std::int64_t ratio, bool rising) {
  constexpr std::int64_t kLearningShare = 8;
  constexpr std::int64_t kMostLate = halves(40);
  position_ += ratio;
  ++change_edges_;
  // Where this edge should be if the data changes again in it, and if it is where the next cell begins.
  const std::int64_t whole = 2 * kOne * change_edges_;
  const std::int64_t again = whole - (2 * kOne - change_start_);
  const std::int64_t end = whole - kOne + change_end_;
  if (ratio > halves(280) && position_ > again + halves(70)) {
    // Two edges were lost, as they can only be in twos: the change's end and a middle after it.
    emit_bit();
    emit_bit();
    changing_ = false;
    at_middle_ = false;
    halves_ = 2;
  } else if (change_edges_ > 2 && ratio < halves(120) && position_ < end - halves(50)) {
    // The change had ended with the edge before.
    changing_ = false;
    data_ = !data_;
    at_middle_ = true;
    halves_ = 1;
  } else if (position_ < (again + end) / 2) {
    changing_ = false;
    just_ended_ = true;
    at_middle_ = false;
    emit_bit();
    const std::int64_t late = std::clamp(position_ - (whole - kOne), -kMostLate, kMostLate);
    change_end_ += (late - change_end_) / kLearningShare;
  } else if (position_ < again + kOne) {
    emit_bit();
    turn(rising);
  } else {
    changing_ = false;
  }
}

// The data changes, with an edge whose direction is the new bit.
void TapeReceiver::turn(bool rising) {
  data_ = zero_known_ ? rising != zero_rises_ : !data_;
}

// Without a leader, which direction is a 1 isn't known, but no character has this many 0s together.
void TapeReceiver::emit_bit() {
  constexpr int kMostZeros = 16;
  constexpr int kMostWaiting = 32;
  const bool bit = data_;
  zeros_ = bit ? 0 : zeros_ + 1;
  if (zeros_ > kMostZeros) {
    data_ = !data_;
    zeros_ = 0;
  }
  if (waiting_count_ < kMostWaiting) {
    waiting_ |= static_cast<std::uint32_t>(bit) << waiting_count_;
    ++waiting_count_;
  }
}

// A tape's leader is a plain tone, and a run of equal intervals gives the speed again.
void TapeReceiver::follow_speed(std::int64_t interval, std::int64_t ratio) {
  constexpr int kEnough = 12;
  const bool agrees = std::abs(interval - last_interval_) * 100 < interval * 6;
  const bool off_speed = std::abs(ratio - kOne) > halves(20);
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
    archive.sync("level", level_);
    archive.sync("loudness", loudness_);
    archive.sync("since_edge", since_edge_);
    archive.sync("since_cross", since_cross_);
    archive.sync("below", below_);
    archive.sync("half_cell", half_cell_);
    archive.sync("last_interval", last_interval_);
    archive.sync("last_ratio", last_ratio_);
    archive.sync("change_start", change_start_);
    archive.sync("change_end", change_end_);
    archive.sync("position", position_);
    archive.sync("change_edges", change_edges_);
    archive.sync("halves", halves_);
    archive.sync("doubts", doubts_);
    archive.sync("alike", alike_);
    archive.sync("zeros", zeros_);
    archive.sync("changing", changing_);
    archive.sync("just_ended", just_ended_);
    archive.sync("at_middle", at_middle_);
    archive.sync("data", data_);
    archive.sync("zero_known", zero_known_);
    archive.sync("zero_rises", zero_rises_);
    archive.sync("waiting", waiting_);
    archive.sync("waiting_count", waiting_count_);
  });
}

} // namespace vitrine::cores::segaai
