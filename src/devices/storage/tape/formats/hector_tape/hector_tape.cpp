// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:JJ Stacino
// Derived from: MAME @ db241df3f0 src/lib/formats/hect_tap.cpp (the .k7/.cin/.for block layout and waveform)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//   Emitted as pulse periods in 3.5 MHz T-states, one TapeBlock per image block, with bounds checks.

#include "devices/storage/tape/formats/hector_tape/hector_tape.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace vitrine::devices {
namespace {

// MAME hect_tap.cpp's sample counts at 44.1 kHz (the values its author measured on a real tape).
constexpr int kHeaderCycles = 77;
constexpr int kZeroCycles = 27;
constexpr int kOneCycles = 50;
constexpr int kSampleHz = 44100;
constexpr int kTapeHz = 3'500'000;
constexpr int kBytesPerForthBlock = 822;

// A block being built: sample runs become pulse periods in 3.5 MHz T-states.
class BlockBuilder {
public:
  explicit BlockBuilder(TapeBlock&& block) : block_(std::move(block)) {}

  // `samples` at 44.1 kHz at one level, in 3.5 MHz T-states. 1 sample is 5000/63 T-states.
  void run(bool level, int samples) {
    if (samples <= 0) {
      return;
    }
    samples_ += samples;
    const std::int64_t target = samples_ * 5000 / 63;
    const int period = static_cast<int>(target - emitted_);
    emitted_ = target;
    if (period > 0) {
      block_.add_period(period, level);
    }
  }

  // MAME's hector_tap_cycle: high for high/2 samples then low for high/2 samples (integer division).
  void cycle(int samples) { pulse(samples / 2, samples / 2); }
  void pulse(int high, int low) {
    run(true, high);
    run(false, low);
  }
  void synchro(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      cycle(kHeaderCycles);
    }
  }
  void byte(std::uint8_t value) {
    for (int bit = 0; bit < 8; ++bit) {
      cycle((value & (1 << bit)) != 0 ? kOneCycles : kZeroCycles);
    }
  }
  // The image bytes this block carried (for the tape panel), when it had any.
  void finish_block(std::vector<std::uint8_t> record) {
    if (!record.empty()) {
      block_.data = std::move(record);
      block_.add_info(TapeInfo::DataBytes, std::to_string(block_.data.size()) + " Bytes");
    }
  }
  TapeBlock take() { return std::move(block_); }

private:
  TapeBlock block_;
  std::int64_t samples_ = 0;
  std::int64_t emitted_ = 0;
};

TapeBlock new_block() {
  TapeBlock block;
  block.type = TapeBlockType::DirectRecording;
  block.initial_level = false;
  return block;
}

std::string lower_extension(std::string_view name) {
  const auto dot = name.rfind('.');
  if (dot == std::string_view::npos) {
    return {};
  }
  std::string ext(name.substr(dot + 1));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

// MAME hector_handle_tap: each block is a length byte (0 means 256) and that many data bytes.
std::vector<TapeBlock> parse_k7(std::span<const std::uint8_t> image) {
  std::vector<TapeBlock> blocks;
  std::size_t data_pos = 0;
  std::uint8_t previous_block = 0;
  BlockBuilder builder(new_block());
  builder.synchro(764); // 768 - 4
  bool first = true;
  while (data_pos < image.size()) {
    if (!first) {
      blocks.push_back(builder.take());
      builder = BlockBuilder(new_block());
    }
    first = false;
    // A block after one ending in FE gets the long gap the loader needs (MAME updates previous_block
    // after deciding, so the gap comes two blocks later: kept as MAME has it).
    builder.synchro(previous_block == 0xFE ? 150 : 4);
    if (data_pos > 1) {
      previous_block = image[data_pos - 1];
    }
    const std::size_t block_size = image[data_pos] == 0 ? 256u : image[data_pos];
    builder.byte(image[data_pos]);
    ++data_pos;
    std::vector<std::uint8_t> record;
    record.push_back(image[data_pos - 1]);
    for (std::size_t i = 0; i < block_size; ++i) {
      if (data_pos >= image.size()) {
        throw TapeFormatError("The Hector tape is truncated inside a block");
      }
      builder.byte(image[data_pos]);
      record.push_back(image[data_pos]);
      ++data_pos;
    }
    builder.finish_block(record);
  }
  builder.byte(0); // MAME finishes the waveform with a zero byte
  blocks.push_back(builder.take());
  return blocks;
}

std::vector<TapeBlock> parse_forth(std::span<const std::uint8_t> image) {
  if (image.empty() || image.size() % kBytesPerForthBlock != 0) {
    throw TapeFormatError("A Hector Forth tape is a multiple of 822 bytes");
  }
  std::vector<TapeBlock> blocks;
  for (std::size_t at = 0; at < image.size(); at += kBytesPerForthBlock) {
    BlockBuilder builder(new_block());
    builder.synchro(768);
    std::vector<std::uint8_t> record;
    for (std::size_t i = 0; i < kBytesPerForthBlock; ++i) {
      const std::uint8_t value = image[at + i];
      builder.byte(value);
      record.push_back(value);
    }
    builder.finish_block(record);
    blocks.push_back(builder.take());
  }
  BlockBuilder builder(new_block());
  builder.byte(0);
  builder.finish_block({});
  blocks.push_back(builder.take());
  return blocks;
}

} // namespace

std::vector<TapeBlock> read_hector_tape(std::span<const std::uint8_t> image, std::string_view name) {
  const std::string ext = lower_extension(name);
  if (ext == "for") {
    return parse_forth(image);
  }
  if (ext == "k7" || ext == "cin") {
    return parse_k7(image);
  }
  throw TapeFormatError("Not a Hector tape image: .k7, .cin and .for are supported");
}

} // namespace vitrine::devices
