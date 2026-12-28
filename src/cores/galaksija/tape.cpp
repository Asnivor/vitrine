// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Krzysztof Strzecha, Miodrag Milanovic
// Derived from: MAME @ db241df3f0 galaxy.cpp and src/lib/formats/gtp_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/galaksija/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace vitrine::cores::galaksija {
namespace {

using devices::TapeBlock;
using devices::TapeBlockType;
using devices::TapeInfo;

// MAME's gtp_cas.cpp times the waveform in 44.1 kHz samples. The shared deck counts periods in
// 3.5 MHz T-states, so the sample lengths are converted with a running remainder; the total
// length stays exact to a T-state.
constexpr int kSampleHz = 44100;
constexpr int kTapeHz = 3500000;
constexpr int kPulseWidth = 30;
constexpr int kPeriod1 = 75;
constexpr int kPeriod0 = 150;
constexpr int kInterbytePause = 225;
constexpr int kInterblockPause = 100000;

class Wave {
public:
  void append(int samples, bool level) {
    remainder_ += static_cast<std::int64_t>(samples) * kTapeHz;
    const auto period = static_cast<int>(remainder_ / kSampleHz);
    remainder_ %= kSampleHz;
    if (period <= 0) {
      return;
    }
    if (!periods_.empty() && levels_.back() == static_cast<std::uint8_t>(level ? 1 : 0)) {
      periods_.back() += period;
    } else {
      periods_.push_back(period);
      levels_.push_back(level ? 1 : 0);
    }
  }

  void byte(std::uint8_t value) {
    for (int index = 0; index < 8; ++index) {
      const bool one = ((value >> index) & 1) != 0;
      if (!one) {
        append(kPulseWidth, false);
        append(kPeriod0 - kPulseWidth, true);
      } else {
        for (int cell = 0; cell < 2; ++cell) {
          append(kPulseWidth, false);
          append(kPeriod1 - kPulseWidth, true);
        }
      }
    }
  }

  void sync() {
    for (int index = 0; index < 100; ++index) {
      if (index != 0) {
        append(kInterbytePause, true);
      }
      byte(0);
    }
  }

  void finish(TapeBlock& block) {
    block.periods = std::move(periods_);
    block.levels = std::move(levels_);
  }

private:
  std::vector<int> periods_;
  std::vector<std::uint8_t> levels_;
  std::int64_t remainder_ = 0;
};

} // namespace

bool looks_like_gtp(std::span<const std::uint8_t> image) {
  if (image.size() < 5) {
    return false;
  }
  std::size_t at = 0;
  int blocks = 0;
  while (at + 5 <= image.size()) {
    const std::uint8_t type = image[at];
    const std::size_t length = image[at + 1] | (static_cast<std::size_t>(image[at + 2]) << 8);
    if (type != 0x00 && type != 0x01 && type != 0x10) {
      return false;
    }
    at += 5;
    if (length > image.size() - at) {
      return false;
    }
    at += length;
    ++blocks;
  }
  return blocks > 0 && at == image.size();
}

std::vector<TapeBlock> read_gtp(std::span<const std::uint8_t> image) {
  std::vector<TapeBlock> blocks;
  std::size_t at = 0;
  while (at + 5 <= image.size()) {
    const std::uint8_t type = image[at];
    const std::size_t length = image[at + 1] | (static_cast<std::size_t>(image[at + 2]) << 8);
    at += 5;
    if (length > image.size() - at) {
      throw devices::TapeFormatError("Truncated GTP block");
    }
    const auto payload = image.subspan(at, length);
    at += length;
    if (type == 0x10) {
      continue;  // a name block
    }
    if (type != 0x00 && type != 0x01) {
      continue;
    }
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    block.data.assign(payload.begin(), payload.end());
    block.add_info(TapeInfo::Title, "GTP data");
    Wave wave;
    wave.append(kInterblockPause, true);
    wave.sync();
    for (std::uint8_t value : payload) {
      wave.append(kInterbytePause, true);
      wave.byte(value);
    }
    wave.finish(block);
    blocks.push_back(std::move(block));
  }
  if (blocks.empty()) {
    throw devices::TapeFormatError("The GTP file has no data blocks");
  }
  return blocks;
}

} // namespace vitrine::cores::galaksija
