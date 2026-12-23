// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/bml3/tape_line.h"

namespace vitrine::cores::bml3 {
namespace {

constexpr int kOneTone = 2400;
constexpr int kOneHalfWaves = 8; // to a bit, at 600 baud
constexpr int kZeroHalfWaves = 4;
constexpr int kBitsAfterStart = 10; // eight of data and two to stop
constexpr std::uint32_t kStopBits = 0x300;

int half_waves_of(bool one, bool fast) {
  const int count = one ? kOneHalfWaves : kZeroHalfWaves;
  return fast ? count / 2 : count;
}

} // namespace

// The limits are one and a half times a one's half wave, between the two tones, and four times it.
TapeReader::TapeReader(int clock_hz)
    : longest_one_(std::int64_t{clock_hz} * 3 / (kOneTone * 4)), silence_(std::int64_t{clock_hz} * 2 / kOneTone) {}

void TapeReader::reset() {
  level_ = false;
  one_ = true;
  count_ = 0;
  edge_ = 0;
}

std::optional<bool> TapeReader::run(bool level, std::int64_t clock) {
  if (level == level_) {
    return std::nullopt;
  }
  return skip(level, 0, clock);
}

std::optional<bool> TapeReader::skip(bool level, std::int64_t rest, std::int64_t clock) {
  const std::int64_t length = clock - edge_ + rest;
  level_ = level;
  edge_ = clock;
  return half_wave(length);
}

std::optional<bool> TapeReader::half_wave(std::int64_t length) {
  if (length > silence_) {
    count_ = 0;
    return std::nullopt;
  }
  const bool one = length <= longest_one_;
  if (one != one_) {
    one_ = one;
    count_ = 0;
  }
  ++count_;
  if (count_ < half_waves_of(one, fast_)) {
    return std::nullopt;
  }
  count_ = 0;
  return one;
}

void TapeReader::sync_state(emu::StateArchive& archive) {
  archive.section("tape_reader", 1, [&] {
    archive.sync("fast", fast_);
    archive.sync("level", level_);
    archive.sync("one", one_);
    archive.sync("count", count_);
    archive.sync("edge", edge_);
  });
}

TapeWriter::TapeWriter(int clock_hz) : one_half_wave_(clock_hz / (kOneTone * 2)) {}

void TapeWriter::run(devices::Mc6850& acia, std::int64_t clock) {
  while (edge_ <= clock) {
    if (half_waves_ == 0) {
      next_bit(acia);
    }
    level_ = !level_;
    --half_waves_;
    edge_ += one_ ? one_half_wave_ : one_half_wave_ * 2;
  }
}

void TapeWriter::next_bit(devices::Mc6850& acia) {
  if (bits_ > 0) {
    one_ = (shift_ & 1) != 0;
    shift_ >>= 1;
    --bits_;
  } else if (!acia.transmit_ready()) {
    shift_ = acia.transmit() | kStopBits;
    bits_ = kBitsAfterStart;
    one_ = false;
  } else {
    one_ = true;
  }
  half_waves_ = half_waves_of(one_, fast_);
}

void TapeWriter::sync_state(emu::StateArchive& archive) {
  archive.section("tape_writer", 1, [&] {
    archive.sync("fast", fast_);
    archive.sync("level", level_);
    archive.sync("one", one_);
    archive.sync("half_waves", half_waves_);
    archive.sync("bits", bits_);
    archive.sync("shift", shift_);
    archive.sync("edge", edge_);
  });
}

} // namespace vitrine::cores::bml3
