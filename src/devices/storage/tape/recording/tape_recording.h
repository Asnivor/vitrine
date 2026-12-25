// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/recording/flac.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::devices {

// A tape as its two tracks of sound, for a machine that uses them apart: a FLAC or PCM WAV file, which stays as it is
// in memory and is read a block at a time. (Machines whose tapes are only data turn a WAV into pulses: formats/wav.)
class TapeRecording {
public:
  struct Sample {
    std::int16_t left = 0;
    std::int16_t right = 0;
  };

  // Throws TapeFormatError.
  explicit TapeRecording(std::vector<std::uint8_t> file);
  TapeRecording(const TapeRecording&) = delete;
  TapeRecording& operator=(const TapeRecording&) = delete;

  [[nodiscard]] int rate() const { return rate_; }
  [[nodiscard]] std::int64_t length() const { return length_; } // in samples of each track

  // Both tracks at a time, silent beyond the ends. A recording of one has it on both.
  [[nodiscard]] Sample at(std::int64_t time) {
    if (time < block_.first || time >= block_.first + block_.length) {
      if (time < 0 || time >= length_) {
        return {};
      }
      load(time);
    }
    const auto index = static_cast<std::size_t>(time - block_.first);
    return index < samples_.size() ? samples_[index] : Sample{};
  }

private:
  void read_wav_header();
  void load(std::int64_t time);

  std::vector<std::uint8_t> file_;
  std::optional<FlacFile> flac_;
  int rate_ = 0;
  int channels_ = 0;
  int bits_ = 0;
  std::int64_t length_ = 0;
  std::size_t wav_data_ = 0;
  FlacFile::Block block_;
  std::vector<Sample> samples_; // the block's
};

} // namespace vitrine::devices
