// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The records are those the BASIC ROM writes and reads: see the README.

#include "devices/storage/tape/formats/l3_tape/l3_tape.h"

#include "devices/storage/tape/formats/fsk_writer.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kLeaderByte = 0xFF;
constexpr std::size_t kLeastLeader = 8;

// A header: two marks, its type, its length, the file's name and kind, and a sum of all but the marks.
constexpr std::uint8_t kHeaderLength = 20;
constexpr std::array<std::uint8_t, 4> kHeaderMarks = {0x01, 0x3C, 0x00, kHeaderLength};
constexpr std::size_t kTypeAt = 2;
constexpr std::size_t kNameAt = 4;
constexpr std::size_t kNameSize = 8;
constexpr std::size_t kKindAt = kNameAt + kNameSize;
constexpr std::size_t kSumAt = kNameAt + kHeaderLength;
constexpr std::size_t kHeaderSize = kSumAt + 1;
constexpr std::uint8_t kEndType = 0xFF; // of a file's last record

constexpr int kTicksPerSecond = 3'500'000;
constexpr FskWriter::Tone kOne{kTicksPerSecond / 4800, 8};
constexpr FskWriter::Tone kZero{kTicksPerSecond / 2400, 4};
constexpr int kStopBits = 2;
constexpr int kCarrier = 600; // ones before the first file, a second of them, and after the last

// The header at the end of the leader that begins at `at`, if there is one.
std::optional<std::span<const std::uint8_t>> header_at(std::span<const std::uint8_t> image, std::size_t at) {
  std::size_t mark = at;
  while (mark < image.size() && image[mark] == kLeaderByte) {
    ++mark;
  }
  if (mark - at < kLeastLeader || image.size() - mark < kHeaderSize) {
    return std::nullopt;
  }
  const auto header = image.subspan(mark, kHeaderSize);
  int sum = 0;
  for (std::size_t index = kTypeAt; index < kSumAt; ++index) {
    sum += header[index];
  }
  if (!std::equal(kHeaderMarks.begin(), kHeaderMarks.end(), header.begin()) || header[kSumAt] != (sum & 0xFF)) {
    return std::nullopt;
  }
  return header;
}

std::string name_of(std::span<const std::uint8_t> header) {
  std::string name;
  for (const std::uint8_t character : header.subspan(kNameAt, kNameSize)) {
    name += character >= 0x20 && character < 0x7F ? static_cast<char>(character) : ' ';
  }
  name.erase(name.find_last_not_of(' ') + 1);
  return name;
}

// Where the next file's leader begins, or the image's end.
std::size_t next_file(std::span<const std::uint8_t> image, std::size_t at) {
  while (at < image.size()) {
    const bool leader_begins = image[at] == kLeaderByte && image[at - 1] != kLeaderByte;
    if (leader_begins && header_at(image, at)) {
      return at;
    }
    ++at;
  }
  return at;
}

} // namespace

// A Thomson TO's tape has the same marks, length and sum, but a file name's ending where this has the kind.
bool is_l3_tape(std::span<const std::uint8_t> image) { return l3_tape_file(image).has_value(); }

std::vector<TapeBlock> read_l3_tape(std::span<const std::uint8_t> image) {
  if (!is_l3_tape(image)) {
    throw TapeFormatError("Not a Basic Master Level 3 tape: it doesn't begin with FFh bytes and a file's header");
  }
  std::vector<TapeBlock> blocks;
  std::size_t at = 0;
  while (at < image.size()) {
    const std::size_t end = next_file(image, at + 1);
    TapeBlock block;
    block.type = TapeBlockType::PureData;
    block.add_info(TapeInfo::Title, name_of(*header_at(image, at)));
    FskWriter signal(block, kZero, kOne, kStopBits);
    if (at == 0) {
      signal.ones(kCarrier);
    }
    const auto bytes = image.subspan(at, end - at);
    for (const std::uint8_t value : bytes) {
      signal.byte(value);
    }
    if (end == image.size()) {
      signal.ones(kCarrier);
    }
    block.data.assign(bytes.begin(), bytes.end());
    blocks.push_back(std::move(block));
    at = end;
  }
  return blocks;
}

std::optional<L3File> l3_tape_file(std::span<const std::uint8_t> image) {
  const auto header = header_at(image, 0);
  constexpr auto kLastKind = static_cast<std::uint8_t>(L3File::Kind::MachineCode);
  if (!header || (*header)[kKindAt] > kLastKind) {
    return std::nullopt;
  }
  return L3File{name_of(*header), static_cast<L3File::Kind>((*header)[kKindAt])};
}

std::vector<L3TapeFile> l3_tape_files(std::span<const std::uint8_t> image) {
  std::vector<L3TapeFile> files;
  std::size_t at = 0;
  while (at < image.size()) {
    const auto header = header_at(image, at);
    if (!header) {
      break;
    }
    const std::size_t end = next_file(image, at + 1);
    L3TapeFile file;
    file.name = name_of(*header);
    file.kind = (*header)[kKindAt];
    at = static_cast<std::size_t>(header->data() - image.data()) + kHeaderSize;
    bool ended = false;
    while (!ended && file.problem.empty()) {
      while (at < end && image[at] != kHeaderMarks[0]) { // the zeros and the leader between the records
        ++at;
      }
      if (end - at < kNameAt + 1) {
        file.problem = "its last record is missing";
      } else if (image[at + 1] != kHeaderMarks[1]) {
        file.problem = "a record is damaged";
      } else if (image[at + kTypeAt] == kEndType) {
        ended = true;
      } else {
        const std::size_t length = image[at + kTypeAt + 1];
        const std::size_t data = at + kNameAt;
        if (end - data < length + 1) {
          file.problem = "its last record is missing";
          break;
        }
        int sum = 0;
        for (std::size_t index = at + kTypeAt; index < data + length; ++index) {
          sum += image[index];
        }
        file.data.insert(file.data.end(), image.begin() + static_cast<std::ptrdiff_t>(data),
                         image.begin() + static_cast<std::ptrdiff_t>(data + length));
        if (image[data + length] != (sum & 0xFF)) {
          file.problem = "a record's sum is wrong";
        }
        at = data + length + 1;
      }
    }
    files.push_back(std::move(file));
    at = end;
  }
  return files;
}

} // namespace vitrine::devices
