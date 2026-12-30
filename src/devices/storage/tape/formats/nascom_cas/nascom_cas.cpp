// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>
#include <utility>

namespace vitrine::devices {

std::vector<NascomCasBlock> read_nascom_cas(std::span<const std::uint8_t> image) {
  const auto valid_at = [&](std::size_t at) {
    if (at + 9 > image.size() || image[at] != 0xFF || image[at + 1] != 0xFF || image[at + 2] != 0xFF ||
        image[at + 3] != 0xFF) {
      return false;
    }
    const auto header = image.subspan(at + 4, 5);
    std::uint8_t sum = 0;
    for (int index = 0; index < 4; ++index) {
      sum = static_cast<std::uint8_t>(sum + header[static_cast<std::size_t>(index)]);
    }
    if (sum != header[4]) {
      return false;
    }
    const std::size_t length = header[2] == 0 ? 256 : header[2];
    if (at + 9 + length + 1 > image.size()) {
      return false;
    }
    std::uint8_t data_sum = 0;
    for (std::size_t index = 0; index < length; ++index) {
      data_sum = static_cast<std::uint8_t>(data_sum + image[at + 9 + index]);
    }
    return data_sum == image[at + 9 + length];
  };

  std::size_t at = 0;
  while (at + 9 <= image.size() && !valid_at(at)) {
    ++at;
  }
  if (at + 9 > image.size()) {
    throw TapeFormatError("Not a Nascom cassette image: no tape record found");
  }
  std::vector<NascomCasBlock> blocks;
  while (at + 9 <= image.size() && valid_at(at)) {
    const auto header = image.subspan(at + 4, 5);
    NascomCasBlock block;
    block.address = static_cast<std::uint16_t>(header[0] | (header[1] << 8));
    block.length_byte = header[2];
    block.number = header[3];
    block.header_checksum = header[4];
    const std::size_t length = block.length_byte == 0 ? 256 : block.length_byte;
    block.data.assign(image.begin() + static_cast<std::ptrdiff_t>(at + 9),
                      image.begin() + static_cast<std::ptrdiff_t>(at + 9 + length));
    block.data_checksum = image[at + 9 + length];
    blocks.push_back(std::move(block));
    // Between records the file keeps a short run of zero bytes; the last record is followed by the
    // emulator's optional auto-run command instead.
    at += 9 + length + 1;
    while (at < image.size() && image[at] == 0x00) {
      ++at;
    }
    if (at + 9 > image.size() || !valid_at(at)) {
      break;
    }
  }
  if (blocks.empty()) {
    throw TapeFormatError("Not a Nascom cassette image");
  }
  return blocks;
}

namespace {

constexpr std::size_t kTapHead = 3;             // the length and the flag
constexpr unsigned kBasicProgram = 0x10FA;      // the first line; a zero is before it
constexpr unsigned kLongestProgram = 0xD000;    // (to BASIC's own ROM)

// The length of the program with the link of 0 at its end, or 0 where the lines don't follow each other.
std::size_t basic_length(std::span<const std::uint8_t> program) {
  std::size_t at = 0;
  while (at + 2 <= program.size()) {
    const unsigned link = program[at] | program[at + 1] << 8;
    if (link == 0) {
      return at == 0 ? 0 : at + 2;
    }
    constexpr std::size_t kShortestLine = 5; // link, number and the zero at the end
    if (link < kBasicProgram + at + kShortestLine || link >= kBasicProgram + program.size() ||
        program[link - kBasicProgram - 1] != 0) {
      return 0;
    }
    at = link - kBasicProgram;
  }
  return 0;
}

// The program in such a .tap, or nothing.
std::span<const std::uint8_t> basic_in_tap(std::span<const std::uint8_t> d) {
  constexpr std::uint8_t kData = 0xFF;
  if (d.size() < kTapHead + 3 || d[2] != kData || d[3] != 0) {
    return {};
  }
  const std::size_t length = d[0] | d[1] << 8;
  if (length < 3 || length + 2 != d.size() || length > kLongestProgram) {
    return {};
  }
  const auto program = d.subspan(kTapHead + 1, length - 3);
  return program.first(basic_length(program));
}

} // namespace

bool is_nascom_basic_tap(std::span<const std::uint8_t> d) { return !basic_in_tap(d).empty(); }

std::vector<std::uint8_t> nascom_cas_from_basic_tap(std::span<const std::uint8_t> d) {
  const auto program = basic_in_tap(d);
  if (program.empty()) {
    throw TapeFormatError("Not a Nascom BASIC program: its lines don't follow each other");
  }
  // CSAVE writes memory from BASIC's pointers on: the ends of the program, the variables and the arrays, which are one
  // after a load, and where DATA is read from.
  constexpr unsigned kPointers = 0x10D6;
  constexpr unsigned kEnds = 3;
  constexpr std::size_t kPage = 256;
  std::vector<std::uint8_t> memory(kBasicProgram - kPointers, 0);
  const unsigned end = kBasicProgram + static_cast<unsigned>(program.size());
  for (unsigned pointer = 0; pointer <= kEnds; ++pointer) {
    const unsigned value = pointer < kEnds ? end : kBasicProgram - 1;
    memory[pointer * 2] = static_cast<std::uint8_t>(value);
    memory[pointer * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
  }
  memory.insert(memory.end(), program.begin(), program.end());

  std::vector<std::uint8_t> cas{0xD3, 0xD3, 0xD3, 'A'};
  const std::size_t blocks = (memory.size() + kPage - 1) / kPage;
  for (std::size_t block = 0; block < blocks; ++block) {
    const auto page = std::span(memory).subspan(block * kPage).first(std::min(kPage, memory.size() - block * kPage));
    const std::size_t address = kPointers + block * kPage;
    const std::array<std::uint8_t, 4> header{static_cast<std::uint8_t>(address), static_cast<std::uint8_t>(address >> 8),
                                             static_cast<std::uint8_t>(page.size()),
                                             static_cast<std::uint8_t>(blocks - 1 - block)};
    const auto sum = [](std::span<const std::uint8_t> bytes) {
      return static_cast<std::uint8_t>(std::accumulate(bytes.begin(), bytes.end(), 0U));
    };
    cas.insert(cas.end(), 4, 0xFF);
    cas.insert(cas.end(), header.begin(), header.end());
    cas.push_back(sum(header));
    cas.insert(cas.end(), page.begin(), page.end());
    cas.push_back(sum(page));
  }
  return cas;
}

} // namespace vitrine::devices
