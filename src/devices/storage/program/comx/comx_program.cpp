// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/comx/comx_program.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kMagicStart = 1;
constexpr std::size_t kHeader = 5; // the kind and the magic
constexpr std::size_t kCodeHeader = kHeader + 3 * 2;
constexpr std::size_t kBasicHeader = kHeader + 5 * 2;
constexpr std::size_t kMemory = 0x10000;

enum Kind : std::uint8_t {
  kMachineCode = 1,
  kBasic = 2,
  kFmBasic = 3,
  kData = 5,
  kBasicAnywhere = 6, // its pointers count from the program's start
};

// Where BASIC keeps the header's five words: the end of the program proper, the end of all of it, the strings, the
// arrays, and the end of the data.
constexpr std::array<std::uint8_t, 5> kPointers = {0x81, 0x83, 0x92, 0x94, 0x99};

std::uint16_t word(std::span<const std::uint8_t> image, std::size_t at) {
  return static_cast<std::uint16_t>((image[at] << 8) | image[at + 1]);
}

CosmacBlock block(std::span<const std::uint8_t> image, std::size_t from, std::uint16_t address) {
  if (image.size() <= from) {
    throw std::runtime_error("The program file has nothing after its header.");
  }
  if (address + image.size() - from > kMemory) {
    throw std::runtime_error("The program does not fit in memory.");
  }
  return {address, {image.begin() + static_cast<std::ptrdiff_t>(from), image.end()}};
}

} // namespace

bool is_comx_program(std::span<const std::uint8_t> image, const ComxFormat& format) {
  return image.size() > kHeader &&
         std::equal(format.magic.begin(), format.magic.end(), image.begin() + static_cast<std::ptrdiff_t>(kMagicStart),
                    [](char letter, std::uint8_t byte) { return static_cast<std::uint8_t>(letter) == byte; });
}

ComxProgram read_comx_program(std::span<const std::uint8_t> image, const ComxFormat& format) {
  ComxProgram program;
  if (is_cosmac_hex(image)) {
    program.blocks = read_cosmac_hex(image);
    return program;
  }
  if (!is_comx_program(image, format)) {
    throw std::runtime_error("This is not one of the machine's program files (it does not say " +
                             std::string(format.magic) + ").");
  }
  const std::uint8_t kind = image[0];
  switch (kind) {
  case kMachineCode:
    if (image.size() <= kCodeHeader) {
      throw std::runtime_error("The program file is too short.");
    }
    program.blocks.push_back(block(image, kCodeHeader, word(image, kHeader)));
    program.start = word(image, kHeader + 4);
    return program;
  case kBasic:
  case kFmBasic:
  case kBasicAnywhere: {
    if (image.size() <= kBasicHeader) {
      throw std::runtime_error("The program file is too short.");
    }
    if (kind == kFmBasic && format.fm_program == 0) {
      throw std::runtime_error("The program is for F&M BASIC, which this machine does not have.");
    }
    program.basic = true;
    const std::uint16_t base = kind == kFmBasic ? format.fm_program : format.program;
    program.blocks.push_back(block(image, kBasicHeader, base));
    for (std::size_t index = 0; index < kPointers.size(); ++index) {
      const std::uint16_t pointer = word(image, kHeader + index * 2);
      const auto value = static_cast<std::uint16_t>(kind == kBasicAnywhere ? pointer + base : pointer);
      program.blocks.push_back({static_cast<std::uint16_t>(format.variables + kPointers[index]),
                                {static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value & 0xFF)}});
    }
    return program;
  }
  case kData:
    throw std::runtime_error("This file holds a program's data, not a program: load it from inside the program.");
  default:
    throw std::runtime_error("The program file is of an unknown kind (" + std::to_string(kind) + ").");
  }
}

} // namespace vitrine::devices
