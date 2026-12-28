// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: HalfElf, Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/hrust.cpp (Hrust's packing)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/snapshot/spg/spg.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr std::string_view kMagic = "SpectrumProg";
constexpr std::size_t kMagicAt = 0x20;
constexpr std::size_t kBlocksAt = 0x100;
constexpr std::size_t kMostBlocks = 256;
constexpr std::size_t kHeader = 0x400;
constexpr std::size_t kUnit = 512;
constexpr std::size_t kPage = 0x4000;

// The bytes of a packed block and, between them, its bits.
class Reader {
public:
  explicit Reader(Bytes data) : data_(data) {}
  std::uint8_t byte() {
    if (at_ >= data_.size()) {
      ended_ = true;
      return 0;
    }
    return data_[at_++];
  }
  [[nodiscard]] bool ended() const { return ended_; }

private:
  Bytes data_;
  std::size_t at_ = 0;
  bool ended_ = false;
};

// What comes out, which copies from itself. What lies before its start reads as 0.
class Output {
public:
  explicit Output(std::size_t most) : most_(most) {}
  void put(int value) {
    if (!full()) {
      bytes_.push_back(static_cast<std::uint8_t>(value));
    }
  }
  void copy(int back, int count) {
    for (; count > 0; --count) {
      const auto from = static_cast<std::size_t>(back);
      put(from <= bytes_.size() ? bytes_[bytes_.size() - from] : 0);
    }
  }
  [[nodiscard]] bool full() const { return bytes_.size() >= most_; }
  std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
  std::vector<std::uint8_t> bytes_;
  std::size_t most_;
};

// MegaLZ's bits come from single bytes, the highest first.
class ByteBits {
public:
  explicit ByteBits(Reader& reader) : reader_(reader) {}
  int bits(int count) {
    int value = 0;
    for (; count > 0; --count) {
      if (left_ == 0) {
        held_ = reader_.byte();
        left_ = 8;
      }
      value = value << 1 | (held_ >> --left_ & 1);
    }
    return value;
  }

private:
  Reader& reader_;
  int held_ = 0;
  int left_ = 0;
};

// Hrust's come from words of two bytes. The next word is read as soon as one is used up.
class WordBits {
public:
  explicit WordBits(Reader& reader) : reader_(reader) { fill(); }
  int bits(int count) {
    int value = 0;
    for (; count > 0; --count) {
      value = value << 1 | (held_ >> --left_ & 1);
      if (left_ == 0) {
        fill();
      }
    }
    return value;
  }

private:
  void fill() {
    held_ = reader_.byte();
    held_ |= reader_.byte() << 8;
    left_ = 16;
  }
  Reader& reader_;
  int held_ = 0;
  int left_ = 0;
};

int word(Bytes data, std::size_t at) { return data[at] | (data[at + 1] << 8); }

} // namespace

std::vector<std::uint8_t> unpack_megalz(Bytes packed, std::size_t most) {
  constexpr int kEndZeros = 7; // more zeros before a length than any length has: the end
  Reader in(packed);
  Output out(most);
  out.put(in.byte());
  ByteBits bits(in);
  // 1 to 256 back, or further
  const auto far_back = [&] {
    if (bits.bits(1) == 0) {
      return 0x100 - in.byte();
    }
    const int high = bits.bits(4);
    return 0x1100 - ((high << 8) | in.byte());
  };
  while (!in.ended() && !out.full()) {
    if (bits.bits(1) != 0) {
      out.put(in.byte());
      continue;
    }
    switch (bits.bits(2)) {
    case 0:
      out.copy(8 - bits.bits(3), 1);
      break;
    case 1:
      out.copy(0x100 - in.byte(), 2);
      break;
    case 2:
      out.copy(far_back(), 3);
      break;
    default: {
      int zeros = 0;
      while (zeros < kEndZeros && bits.bits(1) == 0) {
        ++zeros;
      }
      if (zeros == kEndZeros) {
        return out.take();
      }
      const int length = bits.bits(zeros + 1) + (2 << zeros) + 2;
      out.copy(far_back(), length);
    }
    }
  }
  return out.take();
}

std::vector<std::uint8_t> unpack_hrust(Bytes packed, std::size_t most) {
  Reader in(packed);
  Output out(most);
  WordBits bits(in);
  int far_bits = 2; // of the high byte of the furthest distances
  out.put(in.byte());
  // Two bytes copied from the same distance with a new one between them.
  const auto around = [&](int back) {
    out.copy(back, 1);
    out.put(in.byte());
    out.copy(back, 1);
  };
  while (!in.ended() && !out.full()) {
    if (bits.bits(1) != 0) {
      out.put(in.byte());
      continue;
    }
    int length = 0;
    int two = 0;
    do {
      two = bits.bits(2);
      length += two;
    } while (two == 3 && length != 15);
    if (length == 0) {
      out.copy(8 - bits.bits(3), 1);
      continue;
    }
    if (length == 1) {
      const int kind = bits.bits(2);
      if (kind == 2) {
        const int low = in.byte();
        if (low >= 0xE0) {
          const int rotated = ((low << 1 | 1) & 0xFF) ^ 2;
          if (rotated == 0xFF) {
            ++far_bits;
          } else {
            around(0x100 - rotated + 15);
          }
          continue;
        }
        out.copy(0x100 - low, 2);
      } else {
        out.copy(kind == 3 ? 0x20 - bits.bits(5) : (kind == 0 ? 0x300 : 0x200) - in.byte(), 2);
      }
      continue;
    }
    if (length == 3) {
      if (bits.bits(1) != 0) {
        around(16 - bits.bits(4));
        continue;
      }
      if (bits.bits(1) != 0) {
        for (int count = (6 + bits.bits(4)) * 2; count > 0; --count) {
          out.put(in.byte());
        }
        continue;
      }
      length = bits.bits(7);
      if (length == 15) {
        break; // the end
      }
      if (length < 15) {
        length = length << 8 | in.byte();
      }
    }
    if (length == 2) {
      ++length;
    }
    switch (bits.bits(2)) {
    case 0:
      out.copy(0x200 - in.byte(), length);
      break;
    case 1: {
      const int low = in.byte();
      if (low >= 0xE0) {
        if (length > 3) {
          return out.take(); // not something that the packer writes
        }
        around(0x100 - (((low << 1 | 1) & 0xFF) ^ 3) + 15);
      } else {
        out.copy(0x100 - low, length);
      }
      break;
    }
    case 2:
      out.copy(0x20 - bits.bits(5), length);
      break;
    default: {
      const int most_back = 0x100 << far_bits;
      const int high = bits.bits(far_bits);
      out.copy(most_back - (high << 8 | in.byte()), length);
    }
    }
  }
  return out.take();
}

bool is_spg(Bytes image) {
  return image.size() >= kHeader && std::equal(kMagic.begin(), kMagic.end(), image.begin() + kMagicAt);
}

SpgProgram read_spg(Bytes image) {
  if (!is_spg(image)) {
    throw std::runtime_error("This isn't a Spectrum Prog (.spg) file.");
  }
  const int version = image[0x2C];
  if (version >> 4 != 1) {
    throw std::runtime_error(
        std::format("This .spg file is of version {}.{}. Only version 1 can be read.", version >> 4, version & 15));
  }
  SpgProgram program;
  program.version = std::format("{}.{}", version >> 4, version & 15);
  for (std::size_t at = 0; at < kMagicAt && image[at] >= 0x20 && image[at] < 0x7F; ++at) {
    program.author += static_cast<char>(image[at]);
  }
  program.author.erase(program.author.find_last_not_of(' ') + 1);
  if (image[0x2E] >= 1 && image[0x2E] <= 12) {
    program.made = std::format("{}-{:02}-{:02}", 2000 + image[0x2F], image[0x2E], image[0x2D]);
  }
  program.start = static_cast<std::uint16_t>(word(image, 0x30));
  program.stack = static_cast<std::uint16_t>(word(image, 0x32));
  program.page = image[0x34];
  program.speed = static_cast<std::uint8_t>(std::min(image[0x35] & 3, 2));
  program.interrupts = (image[0x35] & 4) != 0;

  if (kBlocksAt + kMostBlocks * 3 > image.size()) {
    throw std::runtime_error("This .spg file ends before its block table.");
  }
  std::size_t at = kHeader;
  for (std::size_t number = 0; number < kMostBlocks; ++number) {
    const Bytes entry = image.subspan(kBlocksAt + number * 3, 3);
    SpgProgram::Block block;
    block.page = entry[2];
    block.offset = (entry[0] & 31) * kUnit;
    block.packed = ((entry[1] & 31) + 1u) * kUnit;
    if (at >= image.size()) {
      throw std::runtime_error("This .spg file ends before all of its program.");
    }
    const Bytes packed = image.subspan(at, std::min(block.packed, image.size() - at));
    const std::size_t room = kPage - block.offset;
    switch (entry[1] >> 6) {
    case 0:
      block.data.assign(packed.begin(), packed.begin() + static_cast<std::ptrdiff_t>(std::min(packed.size(), room)));
      break;
    case 1:
      block.data = unpack_megalz(packed, room);
      break;
    case 2:
      block.data = unpack_hrust(packed, room);
      break;
    default:
      throw std::runtime_error("This .spg file is packed in a way that isn't known.");
    }
    program.blocks.push_back(std::move(block));
    at += packed.size();
    if ((entry[0] & 0x80) != 0) {
      return program;
    }
  }
  return program;
}

} // namespace vitrine::devices
