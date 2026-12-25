// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/laser500_tape/laser500_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kLeader = 0x80;
constexpr std::uint8_t kSync = 0xFE;
constexpr std::uint8_t kStart = 0xFF;
constexpr std::uint8_t kStartAsLoaded = 0xF1; // what the ROM makes of a first &FF
constexpr std::size_t kLeaderBytes = 255;
constexpr std::size_t kSyncBytes = 5;
constexpr std::size_t kSecondLeader = 10;
constexpr std::size_t kTrailer = 20;
constexpr std::size_t kLongestName = 15;
constexpr std::size_t kLeastLeader = 16; // enough to know the format by
constexpr std::size_t kLeastSync = 4;    // the ROM's own

// Halves, in the deck's periods of 1/3.5 MHz.
constexpr int kShortHalf = 972;
constexpr int kLongHalf = 1944;
constexpr int kGapMilliseconds = 9;

constexpr std::size_t kLineStart = 4; // the link and the line's number
constexpr std::size_t kLongestLine = 256;
constexpr std::size_t kLargestProgram = 0x7000;

void add_cycle(TapeBlock& block, int half) {
  block.add_period(half, true);
  block.add_period(half, false);
}

void add_byte(TapeBlock& block, std::uint8_t value) {
  for (int bit = 7; bit >= 0; --bit) {
    add_cycle(block, kShortHalf);
    if (((value >> bit) & 1) != 0) {
      add_cycle(block, kShortHalf);
      add_cycle(block, kShortHalf);
    } else {
      add_cycle(block, kLongHalf);
    }
  }
}

TapeBlock block_of(std::span<const std::uint8_t> bytes, const std::string& title) {
  TapeBlock block;
  block.type = TapeBlockType::StandardSpeedData;
  block.add_info(TapeInfo::Title, title);
  for (const std::uint8_t value : bytes) {
    add_byte(block, value);
  }
  return block;
}

std::string tape_name(std::string_view name) {
  std::string text;
  for (const char character : name.substr(0, name.rfind('.'))) {
    if (text.size() < kLongestName && std::isalnum(static_cast<unsigned char>(character)) != 0) {
      text += character;
    }
  }
  return text.empty() ? "PROGRAM" : text;
}

} // namespace

// The Laser 200's tapes start the same, but have the addresses at once after the name.
bool is_laser500_cas(std::span<const std::uint8_t> image) {
  std::size_t at = 0;
  const auto skip = [&](std::uint8_t value) {
    const std::size_t from = at;
    while (at < image.size() && image[at] == value) {
      ++at;
    }
    return at - from;
  };
  if (skip(kLeader) < kLeastLeader || skip(kSync) < kLeastSync) {
    return false;
  }
  constexpr std::size_t kLongestHeading = 20; // the type, the name and a zero
  const auto heading = image.subspan(at, std::min(kLongestHeading, image.size() - at));
  const auto end = std::find(heading.begin(), heading.end(), 0);
  if (end == heading.end()) {
    return false;
  }
  at += static_cast<std::size_t>(end - heading.begin()) + 1;
  return skip(kLeader) >= kSecondLeader / 2 && at < image.size() && image[at] == kStart;
}

bool is_laser500_program(std::span<const std::uint8_t> image) {
  if (image.size() <= kLineStart + 1 || image.size() > kLargestProgram) {
    return false;
  }
  const unsigned link = image[0] | (image[1] << 8);
  const bool in_program = link > kLaser500Program + kLineStart && link < kLaser500Program + image.size();
  const bool no_link = image[1] == kStart && (image[0] == kStart || image[0] == kStartAsLoaded);
  const auto line = image.subspan(kLineStart, std::min(kLongestLine, image.size() - kLineStart));
  return (in_program || no_link) && line[0] != 0 && std::find(line.begin(), line.end(), 0) != line.end();
}

std::vector<Laser500TapeFile> laser500_tape_files(std::span<const std::uint8_t> image) {
  std::vector<Laser500TapeFile> files;
  if (is_laser500_program(image)) {
    const auto end = static_cast<std::uint16_t>(kLaser500Program + image.size());
    files.push_back({Laser500TapeFile::kMemory, {}, kLaser500Program, end, {image.begin(), image.end()}, true});
    return files;
  }
  std::size_t at = 0;
  const auto skip = [&](std::uint8_t value) {
    const std::size_t from = at;
    while (at < image.size() && image[at] == value) {
      ++at;
    }
    return at - from;
  };
  while (at < image.size()) {
    if (skip(kSync) < kLeastSync) {
      ++at;
      continue;
    }
    if (at >= image.size()) {
      break;
    }
    Laser500TapeFile file;
    file.type = image[at++];
    while (at < image.size() && image[at] != 0) {
      file.name += static_cast<char>(image[at++]);
    }
    ++at;
    skip(kLeader);
    constexpr std::size_t kHeading = 5; // the &FF and the two addresses
    if (at + kHeading > image.size() || image[at] != kStart) {
      continue;
    }
    file.start = static_cast<std::uint16_t>(image[at + 1] | (image[at + 2] << 8));
    file.end = static_cast<std::uint16_t>(image[at + 3] | (image[at + 4] << 8));
    unsigned sum = image[at + 1] + image[at + 2] + image[at + 3] + image[at + 4];
    at += kHeading;
    const std::size_t size = file.end > file.start ? static_cast<std::size_t>(file.end - file.start) : 0;
    const auto data = image.subspan(at, std::min(size, image.size() - at));
    file.data.assign(data.begin(), data.end());
    at += data.size();
    for (const std::uint8_t value : data) {
      sum += value;
    }
    if (at + 2 <= image.size()) {
      file.sum_right = static_cast<unsigned>(image[at] | (image[at + 1] << 8)) == (sum & 0xFFFF);
      at += 2;
    }
    files.push_back(std::move(file));
  }
  return files;
}

std::vector<TapeBlock> laser500_tape_blocks(std::span<const std::uint8_t> image, std::string_view name) {
  if (is_laser500_cas(image)) {
    const auto files = laser500_tape_files(image);
    return {block_of(image, files.empty() ? "Tape" : files.front().name)};
  }
  if (!is_laser500_program(image)) {
    throw TapeFormatError("Neither a Laser 500 tape (.cas) nor a program from its memory (.bin)");
  }
  const std::string title = tape_name(name);
  std::vector<std::uint8_t> heading(kLeaderBytes, kLeader);
  heading.insert(heading.end(), kSyncBytes, kSync);
  heading.push_back(Laser500TapeFile::kMemory);
  heading.insert(heading.end(), title.begin(), title.end());
  heading.push_back(0);

  std::vector<std::uint8_t> body(kSecondLeader, kLeader);
  body.push_back(kStart);
  unsigned sum = 0;
  const auto add = [&](std::uint8_t value) {
    body.push_back(value);
    sum += value;
  };
  for (const std::size_t address : {std::size_t{kLaser500Program}, kLaser500Program + image.size()}) {
    add(static_cast<std::uint8_t>(address & 0xFF));
    add(static_cast<std::uint8_t>(address >> 8));
  }
  add(image[0] == kStartAsLoaded ? kStart : image[0]);
  for (const std::uint8_t value : image.subspan(1)) {
    add(value);
  }
  body.push_back(static_cast<std::uint8_t>(sum & 0xFF));
  body.push_back(static_cast<std::uint8_t>((sum >> 8) & 0xFF));
  body.insert(body.end(), kTrailer, 0);

  auto first = block_of(heading, "Heading: " + title);
  first.pause_ms = kGapMilliseconds; // the machine stops to compute between the two
  return {std::move(first), block_of(body, title)};
}

} // namespace vitrine::devices
