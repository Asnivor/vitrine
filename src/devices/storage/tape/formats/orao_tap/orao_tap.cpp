// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The list was made out from the files; the signal is the one that the Orao's ROM writes and reads. See the README.

#include "devices/storage/tape/formats/orao_tap/orao_tap.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kListSize = 360;
constexpr std::size_t kFirstEntry = 2; // after the list's size
constexpr std::size_t kEntrySize = 18;
constexpr std::size_t kNameAt = 1; // in an entry
constexpr std::size_t kNameSize = 10;
constexpr std::size_t kTypeAt = 11;
constexpr std::size_t kAddressAt = 12;
constexpr std::size_t kNextAt = 16; // where the next file starts
constexpr std::uint8_t kBasicType = 'B';
constexpr std::uint8_t kMemoryType = 'O';

// A tape without a list: its first byte, and how much of the leader is looked at to know it.
constexpr std::uint8_t kHeardFirst = 0x4F;
constexpr std::size_t kHeardLeader = 16;
constexpr std::size_t kShortestLeader = 60; // ones before a heading; the machine writes 2055

// A file's heading, behind the leader and its last zero.
constexpr std::uint8_t kHeadingMark = 0x1B;
constexpr std::size_t kMarks = 4;
constexpr std::size_t kHeadingName = 5; // the type is before it
constexpr std::size_t kHeadingAddress = 16;

// Half waves, in the tape formats' 3.5 MHz: 9 and 17 samples of 44100 Hz.
constexpr int kZero = 714;
constexpr int kOne = 1349;
constexpr int kEnd = 1'750'000; // half a second

int word_at(std::span<const std::uint8_t> image, std::size_t at) { return image[at] | (image[at + 1] << 8); }

std::string readable(std::span<const std::uint8_t> characters) {
  std::string text;
  for (const std::uint8_t character : characters) {
    switch (character) {
    case '[': text += "Č"; break;
    case '\\': text += "Ć"; break;
    case ']': text += "Đ"; break;
    case '^': text += "Š"; break;
    case '_': text += "Ž"; break;
    case '{': text += "č"; break;
    case '|': text += "ć"; break;
    case '}': text += "đ"; break;
    case '~': text += "š"; break;
    case 0x7F: text += "ž"; break;
    default:
      if (character >= 0x20 && character < 0x7F) {
        text += static_cast<char>(character);
      }
    }
  }
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

bool has_list(std::span<const std::uint8_t> image) {
  if (image.size() <= kListSize || word_at(image, 0) != static_cast<int>(kListSize) || image[kFirstEntry] != 0) {
    return false;
  }
  const std::uint8_t type = image[kFirstEntry + kTypeAt];
  return (type == kBasicType || type == kMemoryType) && image[kListSize] == 0xFF; // the first file's leader
}

bool was_heard(std::span<const std::uint8_t> image) {
  if (image.size() <= kListSize || image[0] != kHeardFirst || (image[1] | 0x80) != 0xFF) {
    return false;
  }
  const auto leader = image.subspan(2, kHeardLeader);
  return std::ranges::all_of(leader, [](std::uint8_t value) { return value == 0xFF; });
}

// The image's bits in the order of the tape: a byte's lowest first, or its highest in a tape as it was heard.
class Bits {
public:
  explicit Bits(std::span<const std::uint8_t> image) : image_(image), highest_first_(!has_list(image)) {}

  [[nodiscard]] std::size_t size() const { return image_.size() * 8; }
  [[nodiscard]] bool at(std::size_t index) const {
    const auto bit = static_cast<int>(index % 8);
    return ((image_[index / 8] >> (highest_first_ ? 7 - bit : bit)) & 1) != 0;
  }
  // Eight of them as the machine puts them together, zeros after the end.
  [[nodiscard]] std::uint8_t byte(std::size_t index) const {
    int value = 0;
    for (std::size_t bit = 0; bit < 8 && index + bit < size(); ++bit) {
      value |= at(index + bit) ? 1 << bit : 0;
    }
    return static_cast<std::uint8_t>(value);
  }

private:
  std::span<const std::uint8_t> image_;
  bool highest_first_;
};

std::vector<OraoFile> listed_files(std::span<const std::uint8_t> image) {
  std::vector<OraoFile> files;
  std::size_t first = kListSize;
  for (std::size_t at = kFirstEntry; at + kEntrySize <= kListSize; at += kEntrySize) {
    OraoFile file;
    file.name = readable(image.subspan(at + kNameAt, kNameSize));
    file.basic = image[at + kTypeAt] == kBasicType;
    file.address = file.basic ? 0 : word_at(image, at + kAddressAt);
    file.first_bit = first * 8;
    const auto next = static_cast<std::size_t>(word_at(image, at + kNextAt));
    const bool more = next > first && next < image.size();
    file.bits = ((more ? next : image.size()) - first) * 8;
    files.push_back(std::move(file));
    if (!more) {
      break;
    }
    first = next;
  }
  return files;
}

// The files by their headings, wherever in a byte they start.
std::vector<OraoFile> heard_files(const Bits& tape) {
  std::vector<OraoFile> files;
  std::size_t ones = 0;
  for (std::size_t at = 0; at < tape.size(); ++at) {
    if (tape.at(at)) {
      ++ones;
      continue;
    }
    const std::size_t leader = at - ones;
    const bool long_enough = ones >= kShortestLeader;
    ones = 0;
    if (!long_enough) {
      continue;
    }
    std::vector<std::uint8_t> heading;
    for (std::size_t index = 0; index < kHeadingAddress + 2; ++index) {
      heading.push_back(tape.byte(at + 1 + index * 8));
    }
    if (std::any_of(heading.begin(), heading.begin() + kMarks,
                    [](std::uint8_t value) { return value != kHeadingMark; })) {
      continue; // the memory behind a heading, or a leader in it
    }
    OraoFile file;
    file.name = readable(std::span<const std::uint8_t>(heading).subspan(kHeadingName, kNameSize));
    file.basic = heading[kMarks] == kBasicType;
    file.address = file.basic ? 0 : word_at(heading, kHeadingAddress);
    file.first_bit = files.empty() ? 0 : leader;
    if (!files.empty()) {
      if (file.basic && files.back().basic && file.name == files.back().name) {
        continue; // the program's next piece
      }
      files.back().bits = leader - files.back().first_bit;
    }
    files.push_back(std::move(file));
  }
  if (!files.empty()) {
    files.back().bits = tape.size() - files.back().first_bit;
  }
  return files;
}

} // namespace

bool is_orao_tap(std::span<const std::uint8_t> image) { return has_list(image) || was_heard(image); }

std::vector<OraoFile> read_orao_tap(std::span<const std::uint8_t> image) {
  std::vector<OraoFile> files;
  if (has_list(image)) {
    files = listed_files(image);
  } else if (was_heard(image)) {
    files = heard_files(Bits(image));
  }
  if (files.empty()) {
    throw TapeFormatError("Not an Orao tape: it needs a list of files in its first 360 bytes, or a heading");
  }
  return files;
}

std::vector<TapeBlock> orao_tape_blocks(std::span<const std::uint8_t> image) {
  const auto files = read_orao_tap(image);
  const Bits tape(image);
  std::vector<TapeBlock> blocks;
  for (const OraoFile& file : files) {
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    block.add_info(TapeInfo::Title,
                   file.name + (file.basic ? ", BASIC, " : ", ") + std::to_string(file.bits / 8) + " bytes");
    for (std::size_t bit = 0; bit < file.bits; ++bit) {
      const std::size_t at = file.first_bit + bit;
      if (bit % 8 == 0) {
        block.data.push_back(tape.byte(at));
      }
      const int half = tape.at(at) ? kOne : kZero;
      block.add_period(half, false);
      block.add_period(half, true);
    }
    blocks.push_back(std::move(block));
  }
  blocks.back().add_period(kEnd, false);
  return blocks;
}

} // namespace vitrine::devices
