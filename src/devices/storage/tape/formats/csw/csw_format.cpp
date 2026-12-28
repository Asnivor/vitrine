// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/CSW/CswConverter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// .csw (Compressed Square Wave, v1 and v2): pulse lengths in samples, RLE or Z-RLE compressed.

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace vitrine::devices {

bool is_csw(std::span<const std::uint8_t> data) {
  constexpr std::string_view kSig = "COMPRESSED SQUARE WAVE";
  if (data.size() < 23 || data[0x16] != 0x1A) {
    return false;
  }
  for (std::size_t i = 0; i < kSig.size(); ++i) {
    if (std::toupper(data[i]) != kSig[i]) {
      return false;
    }
  }
  return true;
}

std::vector<TapeBlock> read_csw(std::span<const std::uint8_t> data) {
  using namespace tape_detail;
  if (!is_csw(data)) {
    throw TapeFormatError("this is not a CSW file");
  }
  const int major = byte(data, 0x17);
  int sample_rate = 0;
  int total_pulses = -1;  // v1 has no count: the whole buffer is pulses
  int flags = 0;
  std::vector<std::uint8_t> pulses;

  if (major == 2) {
    sample_rate = int32(data, 0x19);
    total_pulses = int32(data, 0x1D);
    if (total_pulses < 0) {
      throw TapeFormatError("the CSW file has a negative pulse count");
    }
    if (static_cast<std::size_t>(total_pulses) > 200'000'000) {
      throw TapeFormatError("the CSW file asks for too many pulses");
    }
    const int compression = byte(data, 0x21);
    flags = byte(data, 0x22);
    const int ext = byte(data, 0x23);
    const std::size_t start = 0x34 + static_cast<std::size_t>(ext);
    pulses.resize(static_cast<std::size_t>(std::max(total_pulses, 0)) + 1);
    csw_v2_pulses(bytes(data, start, data.size()), pulses, compression, total_pulses);
  } else if (major == 1) {
    sample_rate = word(data, 0x19);
    const int compression = byte(data, 0x1B);
    flags = byte(data, 0x1C);
    if (compression != 1) {
      throw TapeFormatError("unknown CSW compression type");
    }
    pulses = bytes(data, 0x20, data.size());
  } else {
    throw TapeFormatError("CSW version " + std::to_string(major) + " is not supported");
  }
  if (sample_rate <= 0) {
    throw TapeFormatError("the CSW file has no sample rate");
  }

  TapeBlock t;
  t.type = TapeBlockType::CswRecording;
  t.set_block_id(0x18);
  t.initial_level = (flags & 1) != 0;
  bool level = !t.initial_level;
  // Samples to tape T-states (3.5 MHz, the deck's unit and the WAV reader's) exactly, from the running total. (It was
  // a whole 79 T-states a sample against a 3,494,400 Hz reference, so every CSW played 0.46% fast: backlog 34.)
  constexpr std::int64_t kTstatesPerSecond = 3'500'000;
  std::int64_t sample_total = 0;
  std::int64_t tstates_emitted = 0;
  std::size_t idx = 0;
  for (int emitted = 0; idx < pulses.size() && (total_pulses < 0 || emitted < total_pulses); ++emitted) {
    std::int64_t samples = pulses[idx++];
    if (samples == 0 && idx + 4 <= pulses.size()) {
      samples = static_cast<std::uint32_t>(int32(pulses, idx));
      idx += 4;
    }
    sample_total += samples;
    const std::int64_t tstates_total = sample_total * kTstatesPerSecond / sample_rate;
    level = !level;
    t.add_period(static_cast<int>(std::min<std::int64_t>(tstates_total - tstates_emitted, 0x7FFFFFFF)), level);
    tstates_emitted = tstates_total;
  }
  level = !level;
  t.add_period(kTstatesPerSecond / 10, level); // closing period
  std::vector<TapeBlock> blocks;
  blocks.push_back(std::move(t));
  return blocks;
}

} // namespace vitrine::devices
