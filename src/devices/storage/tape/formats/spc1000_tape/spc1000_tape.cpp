// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <optional>
#include <string_view>

namespace vitrine::devices {
namespace {

using Bits = std::vector<std::uint8_t>;

constexpr std::string_view kPackedMark = "SPC-1000.CASfmt ";

// The ROM's heading.
constexpr std::size_t kHeadingSize = 128;
constexpr std::size_t kNameAt = 1;
constexpr std::size_t kNameSize = 17;
constexpr std::size_t kSizeAt = 0x12;
constexpr std::size_t kLoadAt = 0x14;
constexpr std::size_t kStartAt = 0x16;

constexpr std::size_t kHeadingTone = 22000;
constexpr std::size_t kDataTone = 11000;
constexpr std::size_t kHeadingMark = 40;
constexpr std::size_t kDataMark = 20;
constexpr std::size_t kCopyGap = 256;
constexpr std::size_t kShortestTone = 1000; // no data have so many zeros on end: a one comes before each byte

// The ROM's delays (&03CB and &03ED) in the deck's periods of 1/3.5 MHz.
constexpr int kShortLow = 801;
constexpr int kShortHigh = 827;
constexpr int kLongLow = 1536;
constexpr int kLongHigh = 1566;

std::uint16_t word_at(std::span<const std::uint8_t> bytes, std::size_t at) {
  return static_cast<std::uint16_t>(bytes[at] | (bytes[at + 1] << 8));
}

void append(Bits& bits, std::size_t count, std::uint8_t value) { bits.insert(bits.end(), count, value); }

void append_byte(Bits& bits, unsigned value) {
  bits.push_back(1);
  for (int bit = 7; bit >= 0; --bit) {
    bits.push_back(static_cast<std::uint8_t>((value >> bit) & 1));
  }
}

void append_record(Bits& bits, std::span<const std::uint8_t> bytes, std::size_t tone, std::size_t mark) {
  append(bits, tone, 0);
  append(bits, mark, 1);
  append(bits, mark, 0);
  bits.push_back(1);
  unsigned ones = 0;
  for (const std::uint8_t value : bytes) {
    ones += static_cast<unsigned>(std::popcount(value));
  }
  for (int copy = 0; copy < 2; ++copy) {
    if (copy > 0) {
      append(bits, kCopyGap, 0);
    }
    for (const std::uint8_t value : bytes) {
      append_byte(bits, value);
    }
    append_byte(bits, (ones >> 8) & 0xFF);
    append_byte(bits, ones & 0xFF);
    bits.push_back(1);
  }
}

bool is_program(std::span<const std::uint8_t> image) {
  if (image.size() <= kHeadingSize || image[0] == 0 || image[0] > 5) {
    return false;
  }
  const std::size_t size = word_at(image, kSizeAt);
  // z88dk leaves some bytes after the program
  return size != 0 && kHeadingSize + size <= image.size() && image.size() - kHeadingSize - size < 256;
}

// Reads the records from the bits.
class RecordReader {
public:
  explicit RecordReader(std::span<const std::uint8_t> bits) : bits_(bits) {}

  // To the next tone with a mark after it. The mark's length, or nothing at the end of the tape.
  std::optional<std::size_t> next_mark() {
    while (at_ < bits_.size()) {
      const std::size_t tone = run(0);
      if (tone < kShortestTone) {
        run(1);
        continue;
      }
      const std::size_t ones = run(1);
      if (ones != kHeadingMark && ones != kDataMark) {
        continue;
      }
      if (run(0) == ones && at_ < bits_.size()) {
        ++at_; // the one at the mark's end
        return ones;
      }
    }
    return std::nullopt;
  }

  // The record's first copy, as far as it goes, and whether its count of ones is right.
  std::vector<std::uint8_t> bytes(std::size_t count, bool& right) {
    std::vector<std::uint8_t> out;
    unsigned ones = 0;
    while (out.size() < count + 2 && at_ + 9 <= bits_.size() && bits_[at_] != 0) {
      unsigned value = 0;
      for (std::size_t bit = 1; bit <= 8; ++bit) {
        value = (value << 1) | bits_[at_ + bit];
      }
      at_ += 9;
      out.push_back(static_cast<std::uint8_t>(value));
      if (out.size() <= count) {
        ones += static_cast<unsigned>(std::popcount(value));
      }
    }
    right = out.size() == count + 2 && (ones & 0xFFFF) == ((unsigned{out[count]} << 8) | out[count + 1]);
    out.resize(std::min(out.size(), count));
    return out;
  }

private:
  std::size_t run(std::uint8_t value) {
    const std::size_t from = at_;
    while (at_ < bits_.size() && bits_[at_] == value) {
      ++at_;
    }
    return at_ - from;
  }

  std::span<const std::uint8_t> bits_;
  std::size_t at_ = 0;
};

Spc1000TapeFile read_heading(std::span<const std::uint8_t> bytes) {
  Spc1000TapeFile file;
  file.type = bytes[0];
  for (std::size_t index = kNameAt; index < kNameAt + kNameSize && bytes[index] >= ' '; ++index) {
    file.name.push_back(bytes[index] < 0x7F ? static_cast<char>(bytes[index]) : '?');
  }
  file.size = word_at(bytes, kSizeAt);
  file.load = word_at(bytes, kLoadAt);
  file.start = word_at(bytes, kStartAt);
  return file;
}

// What a block of the tape is, for the tape panel.
std::string describe(std::span<const std::uint8_t> bits) {
  RecordReader reader(bits);
  const auto mark = reader.next_mark();
  if (mark == kHeadingMark) {
    bool right = false;
    const auto bytes = reader.bytes(kHeadingSize, right);
    if (bytes.size() == kHeadingSize) {
      return "Heading: " + read_heading(bytes).name;
    }
  }
  return mark ? "Data" : "Signal";
}

} // namespace

Spc1000TapeForm spc1000_tape_form(std::span<const std::uint8_t> image) {
  if (image.size() > kPackedMark.size() && std::equal(kPackedMark.begin(), kPackedMark.end(), image.begin())) {
    return Spc1000TapeForm::Packed;
  }
  constexpr std::size_t kFewestBits = 1000;
  const auto start = image.first(std::min<std::size_t>(image.size(), 65536));
  if (image.size() >= kFewestBits &&
      std::all_of(start.begin(), start.end(), [](std::uint8_t c) { return c == '0' || c == '1'; })) {
    return Spc1000TapeForm::Text;
  }
  return is_program(image) ? Spc1000TapeForm::Program : Spc1000TapeForm::None;
}

std::vector<std::uint8_t> spc1000_tape_bits(std::span<const std::uint8_t> image) {
  Bits bits;
  switch (spc1000_tape_form(image)) {
  case Spc1000TapeForm::Text:
    bits.reserve(image.size());
    for (const std::uint8_t character : image) {
      if (character == '0' || character == '1') { // some end with a new line
        bits.push_back(character == '1' ? 1 : 0);
      }
    }
    break;
  case Spc1000TapeForm::Packed:
    bits.reserve((image.size() - kPackedMark.size()) * 8);
    for (const std::uint8_t value : image.subspan(kPackedMark.size())) {
      for (int bit = 7; bit >= 0; --bit) {
        bits.push_back(static_cast<std::uint8_t>((value >> bit) & 1));
      }
    }
    break;
  case Spc1000TapeForm::Program:
    append_record(bits, image.first(kHeadingSize), kHeadingTone, kHeadingMark);
    append_record(bits, image.subspan(kHeadingSize, word_at(image, kSizeAt)), kDataTone, kDataMark);
    append(bits, kCopyGap, 0);
    break;
  case Spc1000TapeForm::None:
    throw TapeFormatError("Not an SPC-1000 tape: neither its bits as text (.tap), packed bits (.cas) nor a program "
                          "(.spc)");
  }
  return bits;
}

std::vector<Spc1000TapeFile> spc1000_tape_files(std::span<const std::uint8_t> bits) {
  std::vector<Spc1000TapeFile> files;
  RecordReader reader(bits);
  bool waiting = false; // the last file's data haven't come yet
  while (const auto mark = reader.next_mark()) {
    bool right = false;
    if (*mark == kHeadingMark) {
      const auto bytes = reader.bytes(kHeadingSize, right);
      waiting = bytes.size() == kHeadingSize;
      if (waiting) {
        files.push_back(read_heading(bytes));
        files.back().sum_right = right;
      }
    } else if (waiting) {
      Spc1000TapeFile& file = files.back();
      file.data = reader.bytes(file.size, right);
      file.sum_right = file.sum_right && right;
      waiting = false;
    }
  }
  return files;
}

std::vector<TapeBlock> read_spc1000_tape(std::span<const std::uint8_t> image) {
  const Bits bits = spc1000_tape_bits(image);
  std::vector<TapeBlock> blocks;
  std::size_t from = 0;
  const auto finish = [&](std::size_t to) {
    if (to == from) {
      return;
    }
    const std::span<const std::uint8_t> part(bits.data() + from, to - from);
    TapeBlock& block = blocks.emplace_back();
    block.type = TapeBlockType::PureData;
    block.add_info(TapeInfo::Title, describe(part));
    block.periods.reserve(part.size() * 2);
    block.levels.reserve(part.size() * 2);
    for (const std::uint8_t bit : part) {
      block.add_period(bit != 0 ? kLongLow : kShortLow, false);
      block.add_period(bit != 0 ? kLongHigh : kShortHigh, true);
    }
    from = to;
  };
  // A new block begins with each tone.
  std::size_t zeros = 0;
  for (std::size_t at = 0; at < bits.size(); ++at) {
    zeros = bits[at] == 0 ? zeros + 1 : 0;
    if (zeros == kShortestTone) {
      finish(at + 1 - kShortestTone);
    }
  }
  finish(bits.size());
  return blocks;
}

} // namespace vitrine::devices
