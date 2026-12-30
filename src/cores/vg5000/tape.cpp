// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/lib/formats/vg5k_cas.cpp (the .k7 cassette waveform: its sample rate, silence,
//               synchronisation, short and long cycles, and end-of-byte cycle)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors. The
//               waveform is emitted as periods in 3.5 MHz T-states for Vitrine's shared tape deck, one block
//               per head or data block.

#include "cores/vg5000/tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <stdexcept>

namespace vitrine::cores::vg5000 {

namespace {

constexpr std::int64_t kSampleRate = 44'100;
constexpr std::int64_t kTapeHz = 3'500'000;
constexpr int kSilenceHeadSamples = 44'100;  // one second before a head block
constexpr int kSilenceDataSamples = 10'000;  // before a data block
constexpr int kSynchroHead = 30'000;         // cycles of 5 samples
constexpr int kSynchroData = 7'200;
constexpr int kShortCycle = 5;               // samples in each half of a short cycle
constexpr int kLongCycle = 10;
constexpr int kHeadBlockBytes = 32;

// Converts sample counts at 44.1 kHz to 3.5 MHz T-states exactly, carrying no drift between periods.
class WaveBuilder {
public:
  explicit WaveBuilder(devices::TapeBlock& block) : block_(block) {}

  void silence(int samples) { add(samples, false); }

  // MAME's vg5k_cas_cycle: a high half and a low half of `half` samples each.
  void cycle(int half) {
    add(half, true);
    add(half, false);
  }

  void end_of_byte() {
    for (int i = 0; i < 4; ++i) {
      cycle(kShortCycle);
    }
    cycle(kLongCycle);
  }

  void byte(std::uint8_t value) {
    for (int i = 0; i < 8; ++i) {
      if ((value & 1) != 0) {
        // A one: two short cycles.
        cycle(kShortCycle);
        cycle(kShortCycle);
      } else {
        // A zero: one long cycle.
        cycle(kLongCycle);
      }
      value = static_cast<std::uint8_t>(value >> 1);
    }
    end_of_byte();
  }

  void synchro(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      cycle(kShortCycle);
    }
    end_of_byte();
  }

  [[nodiscard]] std::int64_t samples() const { return samples_; }

private:
  // The tick at the end of `count` samples, rounded to nearest.
  static std::int64_t ticks_of(std::int64_t count) {
    return (count * kTapeHz + kSampleRate / 2) / kSampleRate;
  }

  void add(int samples, bool level) {
    const std::int64_t start = ticks_of(samples_);
    samples_ += samples;
    const std::int64_t end = ticks_of(samples_);
    const auto period = static_cast<int>(end - start);
    if (period > 0) {
      block_.add_period(period, level);
    }
  }

  devices::TapeBlock& block_;
  std::int64_t samples_ = 0;
};

std::string header_title(std::span<const std::uint8_t> header, const std::string& name) {
  // The head block: D3 x 10, a type byte, a seven-byte name (NUL padded), then timing and size fields.
  if (header.size() < 18) {
    return name;
  }
  std::string out;
  for (std::size_t i = 11; i < 18; ++i) {
    const std::uint8_t c = header[i];
    if (c == 0) {
      break;
    }
    if (c >= 0x20 && c < 0x7F) {
      out.push_back(static_cast<char>(c));
    }
  }
  return out.empty() ? name : out;
}

} // namespace

bool is_k7(std::span<const std::uint8_t> data) {
  return data.size() >= 3 && data[0] == 0xD3 && data[1] == 0xD3 && data[2] == 0xD3;
}

std::vector<devices::TapeBlock> read_k7(std::span<const std::uint8_t> image, const std::string& name) {
  if (!is_k7(image)) {
    throw devices::TapeFormatError("Not a VG-5000 .k7 tape (no D3 head signature)");
  }
  std::vector<devices::TapeBlock> blocks;
  std::size_t pos = 0;
  while (pos < image.size()) {
    const std::uint8_t tag = image[pos];
    if (tag == 0xD3) {
      if (pos + kHeadBlockBytes > image.size()) {
        throw devices::TapeFormatError("Truncated VG-5000 .k7 head block");
      }
      devices::TapeBlock block;
      block.type = devices::TapeBlockType::CasData;
      block.initial_level = false;
      const auto raw = image.subspan(pos, kHeadBlockBytes);
      block.data.assign(raw.begin(), raw.end());
      block.add_info(devices::TapeInfo::Title, header_title(raw, name));
      block.add_info(devices::TapeInfo::Bytes, std::to_string(kHeadBlockBytes));
      WaveBuilder wave(block);
      wave.silence(kSilenceHeadSamples);
      wave.synchro(kSynchroHead);
      for (const std::uint8_t value : raw) {
        wave.byte(value);
      }
      blocks.push_back(std::move(block));
      pos += kHeadBlockBytes;
    } else if (tag == 0xD6) {
      // The size is the little-endian word four bytes before the data block: MAME's
      // get_u16le(&casdata[data_pos - 4]) + 20.
      if (pos < 4) {
        throw devices::TapeFormatError("Malformed VG-5000 .k7 data block");
      }
      const std::uint16_t declared = static_cast<std::uint16_t>(image[pos - 4] | (image[pos - 3] << 8));
      const std::size_t block_size = static_cast<std::size_t>(declared) + 20;
      if (pos + block_size > image.size()) {
        throw devices::TapeFormatError("Truncated VG-5000 .k7 data block");
      }
      devices::TapeBlock block;
      block.type = devices::TapeBlockType::CasData;
      block.initial_level = false;
      const auto raw = image.subspan(pos, block_size);
      block.data.assign(raw.begin(), raw.end());
      block.add_info(devices::TapeInfo::Title, name + " (data)");
      block.add_info(devices::TapeInfo::Bytes, std::to_string(block_size));
      WaveBuilder wave(block);
      wave.silence(kSilenceDataSamples);
      wave.synchro(kSynchroData);
      for (const std::uint8_t value : raw) {
        wave.byte(value);
      }
      blocks.push_back(std::move(block));
      pos += block_size;
    } else {
      // MAME skips bytes that are not a block marker.
      ++pos;
    }
  }
  // MAME ends the waveform with 10,000 samples of silence.
  if (!blocks.empty()) {
    devices::TapeBlock tail;
    tail.type = devices::TapeBlockType::CasData;
    tail.initial_level = false;
    WaveBuilder wave(tail);
    wave.silence(kSilenceDataSamples);
    blocks.push_back(std::move(tail));
  }
  return blocks;
}

std::vector<devices::TapeBlock> read_vg5000_tape(std::span<const std::uint8_t> image, const std::string& name) {
  std::string ext;
  const auto dot = name.find_last_of('.');
  if (dot != std::string::npos) {
    ext = name.substr(dot + 1);
  }
  for (auto& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (ext == "k7" || is_k7(image)) {
    return read_k7(image, name);
  }
  return devices::read_tape(image);
}

} // namespace vitrine::cores::vg5000
