// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

[[nodiscard]] bool is_flac(std::span<const std::uint8_t> data);

// Reads a FLAC file (RFC 9639) a block at a time from any place in it. Vitrine's own, all in integers: what it gives is
// the same everywhere. Reading allocates nothing.
class FlacFile {
public:
  static constexpr int kMaxChannels = 8;

  // Finds every block of the file, which must outlive this. Throws TapeFormatError.
  explicit FlacFile(std::span<const std::uint8_t> data);

  [[nodiscard]] int rate() const { return rate_; }
  [[nodiscard]] int channels() const { return channels_; }
  [[nodiscard]] int bits() const { return bits_; }
  [[nodiscard]] std::int64_t frames() const { return frames_; }

  // The frames (a sample of each channel) that read() has ready.
  struct Block {
    std::int64_t first = 0;
    int length = 0;
  };
  // The block with this frame. One that is spoilt is silent.
  Block read(std::int64_t frame);
  [[nodiscard]] std::int32_t sample(int channel, int index) const {
    return samples_[static_cast<std::size_t>(channel)][static_cast<std::size_t>(index)];
  }

private:
  // Where a block's subframes are, and what its header says of them.
  struct Header {
    std::int64_t number = 0; // the block's, or its first frame's
    int length = 0;
    int assignment = 0;
    int bits = 0;
    std::size_t body = 0;
  };
  struct IndexEntry {
    std::int64_t first = 0;
    std::size_t at = 0;
  };
  class BitReader;

  bool read_header(std::size_t at, Header& header) const;
  void read_stream_info(std::size_t at);
  void find_blocks(std::size_t at);
  bool decode(const Header& header);
  static bool read_subframe(BitReader& reader, int bits, std::span<std::int32_t> out);
  static bool read_residual(BitReader& reader, int order, std::span<std::int32_t> out);

  std::span<const std::uint8_t> data_;
  int rate_ = 0;
  int channels_ = 0;
  int bits_ = 0;
  int block_length_ = 0; // the longest
  std::int64_t frames_ = 0;
  std::vector<IndexEntry> index_;
  std::array<std::vector<std::int32_t>, kMaxChannels> samples_;
};

} // namespace vitrine::devices
