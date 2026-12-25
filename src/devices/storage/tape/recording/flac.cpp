// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/recording/flac.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <bit>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kMark = "fLaC";
constexpr std::size_t kMarkBytes = 4;
constexpr std::size_t kStreamInfoBytes = 34;
constexpr int kMaxOrder = 32;
// The channel assignments that hold a difference.
constexpr int kLeftSide = 8;
constexpr int kSideRight = 9;
constexpr int kMidSide = 10;

// The header's check: x^8 + x^2 + x + 1.
std::uint8_t crc8(std::span<const std::uint8_t> data) {
  int crc = 0;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 0x80) != 0 ? ((crc << 1) ^ 0x07) & 0xFF : crc << 1;
    }
  }
  return static_cast<std::uint8_t>(crc);
}

} // namespace

// The file's bits, the highest of each byte first. Past the end it reads zeros, and says so.
class FlacFile::BitReader {
public:
  BitReader(std::span<const std::uint8_t> data, std::size_t at) : data_(data), at_(at) {}

  // Up to 32 bits.
  std::uint32_t bits(int count) {
    if (count == 0) {
      return 0;
    }
    fill();
    const auto value = static_cast<std::uint32_t>(cache_ >> (64 - count));
    take(count);
    return value;
  }
  std::int32_t signed_bits(int count) {
    if (count == 0) {
      return 0;
    }
    const std::uint32_t value = bits(count) << (32 - count);
    return static_cast<std::int32_t>(value) >> (32 - count);
  }
  // How many 0 bits come before the next 1, which is passed over.
  std::uint32_t zeros() {
    std::uint32_t count = 0;
    fill();
    while (cache_ == 0) {
      if (overrun()) {
        return 0;
      }
      count += static_cast<std::uint32_t>(held_);
      held_ = 0;
      fill();
    }
    const int leading = std::countl_zero(cache_);
    take(leading + 1);
    return count + static_cast<std::uint32_t>(leading);
  }
  [[nodiscard]] bool overrun() const { return at_ > data_.size() + sizeof(cache_); }

private:
  void fill() {
    while (held_ <= 56) {
      const std::uint64_t byte = at_ < data_.size() ? data_[at_] : 0;
      ++at_;
      cache_ |= byte << (56 - held_);
      held_ += 8;
    }
  }
  void take(int count) {
    cache_ = count < 64 ? cache_ << count : 0;
    held_ -= count;
  }

  std::span<const std::uint8_t> data_;
  std::size_t at_;
  std::uint64_t cache_ = 0; // the next bit at the top
  int held_ = 0;
};

bool is_flac(std::span<const std::uint8_t> data) {
  return data.size() >= kMarkBytes && std::equal(kMark.begin(), kMark.end(), data.begin(), [](char a, std::uint8_t b) {
           return static_cast<std::uint8_t>(a) == b;
         });
}

FlacFile::FlacFile(std::span<const std::uint8_t> data) : data_(data) {
  if (!is_flac(data)) {
    throw TapeFormatError("this is not a FLAC file");
  }
  constexpr std::size_t kBlockHeader = 4;
  std::size_t at = kMarkBytes;
  bool last = false;
  while (!last) {
    if (at + kBlockHeader > data.size()) {
      throw TapeFormatError("the FLAC file is cut short");
    }
    last = (data[at] & 0x80) != 0;
    const int type = data[at] & 0x7F;
    const std::size_t length = static_cast<std::size_t>(data[at + 1]) << 16 |
                               static_cast<std::size_t>(data[at + 2]) << 8 | data[at + 3];
    at += kBlockHeader;
    if (type == 0 && length >= kStreamInfoBytes && at + kStreamInfoBytes <= data.size()) {
      read_stream_info(at);
    }
    at += length;
  }
  if (rate_ == 0 || block_length_ == 0) {
    throw TapeFormatError("the FLAC file doesn't say what it holds");
  }
  for (int channel = 0; channel < channels_; ++channel) {
    samples_[static_cast<std::size_t>(channel)].assign(static_cast<std::size_t>(block_length_), 0);
  }
  find_blocks(at);
  if (index_.empty()) {
    throw TapeFormatError("the FLAC file has no sound");
  }
}

void FlacFile::read_stream_info(std::size_t at) {
  BitReader reader(data_, at);
  reader.bits(16); // the shortest block
  block_length_ = static_cast<int>(reader.bits(16));
  reader.bits(24); // the smallest and the largest block in bytes
  reader.bits(24);
  rate_ = static_cast<int>(reader.bits(20));
  channels_ = static_cast<int>(reader.bits(3)) + 1;
  bits_ = static_cast<int>(reader.bits(5)) + 1;
  // Its count of frames may be unknown: the blocks are counted instead.
}

bool FlacFile::read_header(std::size_t at, Header& header) const {
  constexpr std::size_t kLongest = 16;
  if (at + kLongest > data_.size() || data_[at] != 0xFF || (data_[at + 1] & 0xFE) != 0xF8) {
    return false;
  }
  const int length_code = data_[at + 2] >> 4;
  const int rate_code = data_[at + 2] & 15;
  header.assignment = data_[at + 3] >> 4;
  const int bits_code = data_[at + 3] >> 1 & 7;
  if (length_code == 0 || rate_code == 15 || header.assignment > kMidSide || bits_code == 3 ||
      (data_[at + 3] & 1) != 0) {
    return false;
  }
  constexpr std::array<int, 8> kBits{0, 8, 12, 0, 16, 20, 24, 32};
  header.bits = bits_code == 0 ? bits_ : kBits[static_cast<std::size_t>(bits_code)];

  // The number is written as UTF-8 writes a character, for up to 36 bits.
  std::size_t next = at + 4;
  const std::uint8_t lead = data_[next++];
  const int ones = std::countl_one(lead);
  if (ones == 1 || ones == 8) {
    return false;
  }
  header.number = ones == 0 ? lead : lead & (0x7F >> ones);
  for (int more = 1; more < ones; ++more) {
    if ((data_[next] & 0xC0) != 0x80) {
      return false;
    }
    header.number = header.number << 6 | (data_[next++] & 0x3F);
  }

  if (length_code == 1) {
    header.length = 192;
  } else if (length_code <= 5) {
    header.length = 576 << (length_code - 2);
  } else if (length_code == 6) {
    header.length = data_[next++] + 1;
  } else if (length_code == 7) {
    header.length = (data_[next] << 8 | data_[next + 1]) + 1;
    next += 2;
  } else {
    header.length = 256 << (length_code - 8);
  }
  if (rate_code == 12) {
    ++next;
  } else if (rate_code > 12) {
    next += 2;
  }
  const int channels = header.assignment < kLeftSide ? header.assignment + 1 : 2;
  if (channels != channels_ || header.length > block_length_ || next >= data_.size() ||
      crc8(data_.subspan(at, next - at)) != data_[next]) {
    return false;
  }
  header.body = next + 1;
  return true;
}

// The headers have a mark, a check and a number that goes up, so they can be found without decoding what is between.
void FlacFile::find_blocks(std::size_t at) {
  const bool by_frame = at + 1 < data_.size() && (data_[at + 1] & 1) != 0;
  std::int64_t blocks = 0;
  while (at + 1 < data_.size()) {
    const auto found = std::find(data_.begin() + static_cast<std::ptrdiff_t>(at), data_.end(), std::uint8_t{0xFF});
    at = static_cast<std::size_t>(found - data_.begin());
    Header header;
    if (read_header(at, header) && header.number == (by_frame ? frames_ : blocks)) {
      index_.push_back({frames_, at});
      frames_ += header.length;
      ++blocks;
      at = header.body;
    } else {
      ++at;
    }
  }
}

FlacFile::Block FlacFile::read(std::int64_t frame) {
  const auto after = std::ranges::upper_bound(index_, frame, {}, &IndexEntry::first);
  if (after == index_.begin() || frame >= frames_) {
    return {};
  }
  const IndexEntry& entry = *(after - 1);
  Header header;
  if (!read_header(entry.at, header)) {
    return {};
  }
  if (!decode(header)) {
    for (int channel = 0; channel < channels_; ++channel) {
      std::ranges::fill(samples_[static_cast<std::size_t>(channel)], 0);
    }
  }
  return {entry.first, header.length};
}

bool FlacFile::decode(const Header& header) {
  BitReader reader(data_, header.body);
  const auto length = static_cast<std::size_t>(header.length);
  for (int channel = 0; channel < channels_; ++channel) {
    const bool side = (channel == 1 && (header.assignment == kLeftSide || header.assignment == kMidSide)) ||
                      (channel == 0 && header.assignment == kSideRight);
    const auto out = std::span(samples_[static_cast<std::size_t>(channel)]).first(length);
    if (!read_subframe(reader, header.bits + (side ? 1 : 0), out)) {
      return false;
    }
  }
  if (header.assignment < kLeftSide) {
    return true;
  }
  for (std::size_t index = 0; index < length; ++index) {
    std::int32_t& first = samples_[0][index];
    std::int32_t& second = samples_[1][index];
    switch (header.assignment) {
    case kLeftSide: second = first - second; break;
    case kSideRight: first += second; break;
    default: {
      const std::int32_t side = second;
      const std::int32_t middle = first * 2 + (side & 1);
      first = (middle + side) >> 1;
      second = (middle - side) >> 1;
      break;
    }
    }
  }
  return true;
}

bool FlacFile::read_subframe(BitReader& reader, int bits, std::span<std::int32_t> out) {
  if (reader.bits(1) != 0) {
    return false;
  }
  const int type = static_cast<int>(reader.bits(6));
  int wasted = 0;
  if (reader.bits(1) != 0) {
    wasted = static_cast<int>(reader.zeros()) + 1;
  }
  bits -= wasted;
  if (bits < 1 || bits > 32) { // a difference of 32-bit samples isn't read
    return false;
  }

  constexpr int kConstant = 0;
  constexpr int kVerbatim = 1;
  constexpr int kFixed = 8;
  constexpr int kLinear = 32;
  if (type == kConstant) {
    std::ranges::fill(out, reader.signed_bits(bits));
  } else if (type == kVerbatim) {
    for (std::int32_t& sample : out) {
      sample = reader.signed_bits(bits);
    }
  } else {
    // Each sample is foretold from those before it, and the file has the error.
    static constexpr std::array<std::array<int, 4>, 5> kFixedCoefficients{{
        {0, 0, 0, 0},
        {1, 0, 0, 0},
        {2, -1, 0, 0},
        {3, -3, 1, 0},
        {4, -6, 4, -1},
    }};
    constexpr int kMaxFixedOrder = 4;
    const bool linear = type >= kLinear;
    const int order = linear ? type - kLinear + 1 : type - kFixed;
    if (order < 0 || order > (linear ? kMaxOrder : kMaxFixedOrder) || static_cast<std::size_t>(order) > out.size()) {
      return false;
    }
    for (int index = 0; index < order; ++index) {
      out[static_cast<std::size_t>(index)] = reader.signed_bits(bits);
    }
    std::array<int, kMaxOrder> coefficients{};
    int shift = 0;
    if (linear) {
      const int precision = static_cast<int>(reader.bits(4)) + 1;
      shift = reader.signed_bits(5);
      if (precision == 16 || shift < 0) {
        return false;
      }
      for (int index = 0; index < order; ++index) {
        coefficients[static_cast<std::size_t>(index)] = reader.signed_bits(precision);
      }
    } else {
      std::ranges::copy(kFixedCoefficients[static_cast<std::size_t>(order)], coefficients.begin());
    }
    if (!read_residual(reader, order, out)) {
      return false;
    }
    for (std::size_t at = static_cast<std::size_t>(order); at < out.size(); ++at) {
      std::int64_t sum = 0;
      for (std::size_t back = 0; back < static_cast<std::size_t>(order); ++back) {
        sum += static_cast<std::int64_t>(coefficients[back]) * out[at - 1 - back];
      }
      out[at] = static_cast<std::int32_t>(out[at] + (sum >> shift));
    }
  }
  if (wasted != 0) {
    for (std::int32_t& sample : out) {
      sample <<= wasted;
    }
  }
  return !reader.overrun();
}

bool FlacFile::read_residual(BitReader& reader, int order, std::span<std::int32_t> out) {
  const std::uint32_t method = reader.bits(2);
  if (method > 1) {
    return false;
  }
  const int parameter_bits = method == 0 ? 4 : 5;
  const std::uint32_t escape = method == 0 ? 15 : 31;
  const auto partitions = std::size_t{1} << reader.bits(4);
  const std::size_t length = out.size() / partitions;
  if (length < static_cast<std::size_t>(order) || length * partitions != out.size()) {
    return false;
  }
  auto at = static_cast<std::size_t>(order);
  for (std::size_t partition = 1; partition <= partitions; ++partition) {
    const std::uint32_t parameter = reader.bits(parameter_bits);
    const int raw_bits = parameter == escape ? static_cast<int>(reader.bits(5)) : 0;
    for (; at < partition * length; ++at) {
      if (parameter == escape) {
        out[at] = reader.signed_bits(raw_bits);
        continue;
      }
      const std::uint32_t high = reader.zeros();
      const std::uint32_t folded = high << parameter | reader.bits(static_cast<int>(parameter));
      // Even ones are positive, odd ones negative.
      out[at] = static_cast<std::int32_t>(folded >> 1) ^ -static_cast<std::int32_t>(folded & 1);
    }
    if (reader.overrun()) {
      return false;
    }
  }
  return true;
}

} // namespace vitrine::devices
