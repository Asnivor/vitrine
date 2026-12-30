// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/lib/formats/rk_cas.cpp (the RK, RKR, GAM waveforms: the 256-byte header, the
//   &E6 sync byte and the 20/22/60-sample half-bits at 44 kHz)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
//   A Vitrine tape format: the 44 kHz sample runs become pulse periods in 3.5 MHz T-states (the shared
//   deck's unit) and the image's bytes are kept in the block for loader acceleration.

#include "devices/storage/tape/formats/tape_formats.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vitrine::devices {

namespace {

constexpr int kSampleHz = 44000;
constexpr int kTapeHz = 3500000;
constexpr int kHeaderLength = 256;
constexpr std::uint8_t kSyncByte = 0xE6;

class Wave {
public:
  void samples(int count, bool high) {
    if (count <= 0) {
      return;
    }
    remainder_ += static_cast<std::int64_t>(count) * kTapeHz;
    const int period = static_cast<int>(remainder_ / kSampleHz);
    remainder_ %= kSampleHz;
    if (period <= 0) {
      return;
    }
    const std::uint8_t level = high ? 1 : 0;
    if (!periods_.empty() && levels_.back() == level) {
      periods_.back() += period;
    } else {
      periods_.push_back(period);
      levels_.push_back(level);
    }
  }
  void bit(bool one, int bitsize) {
    if (one) {
      samples(bitsize, true);
      samples(bitsize, false);
    } else {
      samples(bitsize, false);
      samples(bitsize, true);
    }
  }
  void byte(std::uint8_t value, int bitsize) {
    for (int bit = 7; bit >= 0; --bit) {
      bit_one(((value >> bit) & 1) != 0, bitsize);
    }
  }
  void finish(TapeBlock& block) {
    block.periods = std::move(periods_);
    block.levels = std::move(levels_);
  }

private:
  void bit_one(bool one, int bitsize) { bit(one, bitsize); }
  std::vector<int> periods_;
  std::vector<std::uint8_t> levels_;
  std::int64_t remainder_ = 0;
};

int bitsize_of(RkFormat format) {
  switch (format) {
  case RkFormat::Rk22: return 22;
  case RkFormat::Rk60: return 60;
  case RkFormat::Rk14: return 14;
  case RkFormat::Rk10: return 10;
  case RkFormat::Rk20:
  case RkFormat::Gam:
  default: return 20;
  }
}

} // namespace

std::vector<TapeBlock> read_rk_cas(std::span<const std::uint8_t> data, RkFormat format) {
  if (data.empty()) {
    throw TapeFormatError("The RK tape image is empty");
  }
  const int bitsize = bitsize_of(format);
  TapeBlock block;
  block.type = TapeBlockType::DirectRecording;
  block.data.assign(data.begin(), data.end());
  block.add_info(TapeInfo::Title, "RK data");
  block.add_info(TapeInfo::DataBytes, std::to_string(data.size()) + " bytes");
  Wave wave;
  for (int i = 0; i < kHeaderLength; ++i) {
    wave.byte(0x00, bitsize);
  }
  if (format != RkFormat::Gam) {
    wave.byte(kSyncByte, bitsize);
  }
  for (const std::uint8_t value : data) {
    wave.byte(value, bitsize);
  }
  wave.finish(block);
  return {std::move(block)};
}

} // namespace vitrine::devices
