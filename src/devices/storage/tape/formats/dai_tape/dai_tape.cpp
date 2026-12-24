// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/dai_tape/dai_tape.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <bit>
#include <format>

namespace vitrine::devices {
namespace {

using View = std::span<const std::uint8_t>;

constexpr std::uint8_t kFirstCheck = 0x56;
constexpr std::size_t kLength = 3; // and its check
constexpr std::uint8_t kStartByte = 0x55;

// A part: false once the image is over.
bool read_part(View image, std::size_t& at, std::vector<std::uint8_t>& out, int& bad_checks) {
  if (at + kLength > image.size()) {
    at = image.size();
    return false;
  }
  const View length = image.subspan(at, 2);
  bad_checks += dai_tape_check(length) != image[at + 2] ? 1 : 0;
  const std::size_t size = static_cast<std::size_t>(length[0]) << 8 | length[1];
  at += kLength;
  const View bytes = image.subspan(at, std::min(size, image.size() - at));
  out.assign(bytes.begin(), bytes.end());
  at += bytes.size();
  if (at == image.size()) {
    return false;
  }
  bad_checks += dai_tape_check(bytes) != image[at] ? 1 : 0;
  ++at;
  return true;
}

// The ROM's cassette signal. A bit is two cycles of the tape, and which is the longer says what it is. The times are
// those of the delay loops that write it, in cycles of the 2 MHz CPU.
class Signal {
public:
  explicit Signal(TapeBlock& block) : block_(block) {}

  void leader(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      cycles(kShort, kShort);
    }
  }
  void trailer(int bits) {
    for (int bit = 0; bit < bits; ++bit) {
      cycles(kTrailer, kShort);
    }
  }
  void bit(bool one) {
    if (one) {
      cycles(kLong, kShort);
    } else {
      cycles(kShort, kLong);
    }
  }
  void byte(std::uint8_t value) {
    for (int number = 7; number >= 0; --number) {
      bit(((value >> number) & 1) != 0);
    }
  }

private:
  static constexpr int kShort = 0x24;
  static constexpr int kLong = 0x3C;
  static constexpr int kTrailer = 0x18;

  void cycles(int first, int second) {
    half(true, 15 * first + 27);
    half(false, 15 * (first - 3) + 97);
    half(true, 15 * second + 27);
    half(false, 15 * (second - 11) + 142);
  }
  // From the CPU's 2 MHz to a tape's 3.5 MHz.
  void half(bool level, int cpu_cycles) {
    time_ += std::int64_t{cpu_cycles} * 7;
    const std::int64_t now = time_ / 4;
    block_.periods.push_back(static_cast<int>(now - written_));
    block_.levels.push_back(level ? 1 : 0);
    written_ = now;
  }

  TapeBlock& block_;
  std::int64_t time_ = 0; // in quarters of a T-state
  std::int64_t written_ = 0;
};

const char* kind_name(DaiFile::Kind kind) {
  switch (kind) {
  case DaiFile::Kind::Basic:
    return "BASIC";
  case DaiFile::Kind::Memory:
    return "Machine code";
  case DaiFile::Kind::Array:
    break;
  }
  return "Array";
}

} // namespace

std::uint8_t dai_tape_check(View bytes) {
  std::uint8_t check = kFirstCheck;
  for (const std::uint8_t byte : bytes) {
    check = std::rotl(static_cast<std::uint8_t>(check ^ byte), 1);
  }
  return check;
}

bool is_dai_tape(View image) {
  if (image.size() < 1 + kLength || image[0] < '0' || image[0] > '2') {
    return false;
  }
  const std::size_t name = static_cast<std::size_t>(image[1]) << 8 | image[2];
  return dai_tape_check(image.subspan(1, 2)) == image[3] && 1 + kLength + name < image.size();
}

std::vector<DaiFile> dai_tape_files(View image) {
  std::vector<DaiFile> files;
  std::size_t at = 0;
  while (is_dai_tape(image.subspan(at))) {
    DaiFile& file = files.emplace_back();
    file.kind = static_cast<DaiFile::Kind>(image[at]);
    file.begin = at;
    ++at;
    std::vector<std::uint8_t> name;
    const bool whole = read_part(image, at, name, file.bad_checks) && read_part(image, at, file.first, file.bad_checks) &&
                       read_part(image, at, file.second, file.bad_checks);
    file.cut_short = !whole;
    file.end = at;
    for (const std::uint8_t letter : name) {
      file.name += letter >= 0x20 && letter < 0x7F ? static_cast<char>(letter) : '?';
    }
  }
  return files;
}

std::vector<TapeBlock> read_dai_tape(View image) {
  constexpr int kLeadIn = 2024;
  constexpr int kLeadOut = 128;
  std::vector<TapeBlock> blocks;
  for (const DaiFile& file : dai_tape_files(image)) {
    TapeBlock& block = blocks.emplace_back();
    block.type = TapeBlockType::CasData;
    block.initial_level = false;
    const View bytes = image.subspan(file.begin, file.end - file.begin);
    block.data.assign(bytes.begin(), bytes.end());
    block.add_info(TapeInfo::Title, std::format("\"{}\", {} bytes", file.name, file.second.size()));
    block.add_info(TapeInfo::Program, file.name);
    block.add_info(TapeInfo::Type, kind_name(file.kind));
    block.add_info(TapeInfo::DataBytes, std::to_string(file.second.size()));
    Signal signal(block);
    signal.leader(kLeadIn);
    signal.bit(true);
    signal.byte(kStartByte);
    for (const std::uint8_t byte : bytes) {
      signal.byte(byte);
    }
    signal.trailer(kLeadOut);
  }
  if (blocks.empty()) {
    throw TapeFormatError("Not a DAI tape: it doesn't start with one of its files");
  }
  return blocks;
}

} // namespace vitrine::devices
