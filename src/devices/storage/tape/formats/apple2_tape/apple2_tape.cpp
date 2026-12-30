// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/apple2_tape/apple2_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

// Half waves, in the tape formats' clock of 3.5 MHz: the tone's are 650 us, a 0's 250 us and a 1's 500 us, and a short
// one of 200 us ends the tone. The recordings that are left are uneven, and the ROM forgives much.
constexpr int kMicrosecond2 = 7; // two microseconds
constexpr int kShortestTone = 450 * kMicrosecond2 / 2;
constexpr int kLongestTone = 1000 * kMicrosecond2 / 2;
constexpr int kLongestSync = 400 * kMicrosecond2 / 2;
constexpr int kLongestZero = 750 * kMicrosecond2 / 2; // two half waves from here on
constexpr int kLongestOne = 1150 * kMicrosecond2 / 2;
constexpr int kSpoilt = 20;     // half waves of tone that a click costs
constexpr std::size_t kMostRecords = 64; // on a tape
constexpr int kLeastTone = 200; // half waves of tone before a record: far fewer than any ROM writes

class Reader {
public:
  Reader(std::vector<Apple2TapeRecord>& records, std::size_t limit) : records_(records), limit_(limit) {}

  // A half wave of the signal.
  void half_wave(int length) {
    if (full()) {
      return;
    }
    time_ += length;
    if (in_record_) {
      data_half(length);
    } else {
      tone_half(length);
    }
  }
  void end() {
    if (in_record_) {
      end_record();
    }
  }
  [[nodiscard]] bool full() const { return records_.size() >= limit_; }

private:
  void tone_half(int length) {
    if (length >= kShortestTone && length <= kLongestTone) {
      ++tone_;
    } else if (tone_ >= kLeastTone && length <= kLongestSync) {
      in_record_ = true;
      start_ = time_;
      after_sync_ = true;
      tone_ = 0;
      first_half_ = 0;
      bits_ = 0;
      value_ = 0;
      bytes_.clear();
    } else {
      tone_ = std::max(0, tone_ - kSpoilt); // a click
    }
  }

  void data_half(int length) {
    if (after_sync_) {
      after_sync_ = false; // the other half of the sync wave
      return;
    }
    if (first_half_ == 0) {
      first_half_ = length;
      return;
    }
    const int wave = first_half_ + length;
    const int first = first_half_;
    first_half_ = 0;
    if (wave > kLongestOne) {
      // the last bit's second half may go on into the silence: its first half tells which it is
      constexpr int kLastBit = 7;
      if (bits_ == kLastBit && first <= kLongestOne / 2) {
        add_bit(first > kLongestZero / 2);
      }
      end_record();
      return;
    }
    add_bit(wave > kLongestZero);
  }
  void add_bit(bool one) {
    value_ = static_cast<std::uint8_t>(value_ << 1 | (one ? 1 : 0));
    if (++bits_ == 8) {
      bytes_.push_back(value_);
      bits_ = 0;
    }
  }

  void end_record() {
    in_record_ = false;
    if (bytes_.size() < 2) {
      return;
    }
    std::uint8_t sum = 0xFF;
    std::size_t good = 0; // the last place where the bytes so far have their sum
    for (std::size_t at = 0; at < bytes_.size(); ++at) {
      if (at + 1 >= bytes_.size() - std::min<std::size_t>(bytes_.size() - 1, kTrailing) && sum == bytes_[at]) {
        good = at;
      }
      sum ^= bytes_[at];
    }
    Apple2TapeRecord record;
    record.good = good != 0;
    bytes_.resize(good != 0 ? good : bytes_.size() - 1);
    record.data = bytes_;
    record.start = start_;
    record.end = time_;
    records_.push_back(std::move(record));
  }

  static constexpr std::size_t kTrailing = 2; // bytes that the end of the signal may seem to add

  std::vector<Apple2TapeRecord>& records_;
  std::size_t limit_;
  std::int64_t time_ = 0;
  std::int64_t start_ = 0;
  int tone_ = 0;
  bool in_record_ = false;
  bool after_sync_ = false;
  int first_half_ = 0;
  int bits_ = 0;
  std::uint8_t value_ = 0;
  std::vector<std::uint8_t> bytes_;
};

} // namespace

std::vector<Apple2TapeRecord> read_apple2_tape(std::span<const TapeBlock> tape, std::size_t limit) {
  std::vector<Apple2TapeRecord> records;
  Reader reader(records, limit);
  for (const TapeBlock& block : tape) {
    // Periods at one level are one half wave.
    int length = 0;
    bool level = block.initial_level;
    for (std::size_t at = 0; at < block.periods.size() && !reader.full(); ++at) {
      const bool next = at < block.levels.size() ? block.levels[at] != 0 : (at == 0 ? level : !level);
      if (next != level && length > 0) {
        reader.half_wave(length);
        length = 0;
      }
      level = next;
      length += block.periods[at];
    }
    if (length > 0) {
      reader.half_wave(length);
    }
  }
  reader.end();
  return records;
}

std::vector<TapeBlock> read_apple2_wav(std::span<const std::uint8_t> wav) {
  struct Reading {
    std::vector<TapeBlock> tape;
    std::size_t whole = 0; // bytes in records whose sums are right
    bool spoilt = true;    // some aren't, or there are none
  };
  const auto read = [&](WavReading reading) {
    Reading out;
    out.tape = read_wav(wav, reading);
    const auto records = read_apple2_tape(out.tape, kMostRecords);
    out.spoilt = records.empty();
    for (const auto& record : records) {
      out.whole += record.good ? record.data.size() : 0;
      out.spoilt = out.spoilt || !record.good;
    }
    return out;
  };
  Reading best = read({});
  for (const WavReading& other : {kFineWav, kWavSlope}) {
    if (!best.spoilt) {
      break;
    }
    if (Reading reading = read(other); reading.whole > best.whole) {
      best = std::move(reading);
    }
  }
  return std::move(best.tape);
}

Apple2TapeKind apple2_tape_kind(std::span<const Apple2TapeRecord> records) {
  if (records.empty()) {
    return Apple2TapeKind::kNothing;
  }
  constexpr std::size_t kIntegerLength = 2;
  constexpr std::size_t kApplesoftLength = 3;
  const std::size_t first = records.front().data.size();
  if (records.size() > 1 && first == kIntegerLength) {
    return Apple2TapeKind::kIntegerBasic;
  }
  if (records.size() > 1 && first == kApplesoftLength) {
    return Apple2TapeKind::kApplesoft;
  }
  return Apple2TapeKind::kMemory;
}

} // namespace vitrine::devices
