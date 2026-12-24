// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/cosmac/cosmac_program.h"

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <string>

namespace vitrine::devices {
namespace {

constexpr std::uint16_t kChip8Start = 0x200;
constexpr std::uint16_t kChip8XStart = 0x300;
constexpr std::size_t kMemorySize = 0x10000;

[[nodiscard]] char lower(char character) {
  return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
}

[[nodiscard]] std::string extension_of(std::string_view name) {
  const std::size_t dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  std::transform(extension.begin(), extension.end(), extension.begin(), lower);
  return extension;
}

[[nodiscard]] int hex_digit(char character) {
  const char digit = lower(character);
  if (digit >= '0' && digit <= '9') {
    return digit - '0';
  }
  return digit >= 'a' && digit <= 'f' ? digit - 'a' + 10 : -1;
}

// Every hex digit of a line, in order; nothing if there is anything else in it but spaces.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> digits_of(std::string_view line) {
  std::vector<std::uint8_t> digits;
  for (const char character : line) {
    if (character == ' ' || character == '\t') {
      continue;
    }
    const int digit = hex_digit(character);
    if (digit < 0) {
      return std::nullopt;
    }
    digits.push_back(static_cast<std::uint8_t>(digit));
  }
  return digits;
}

void append(std::vector<CosmacBlock>& blocks, std::uint16_t address, std::span<const std::uint8_t> bytes) {
  if (address + bytes.size() > kMemorySize) {
    throw std::runtime_error("This HEX file runs past the end of memory.");
  }
  if (bytes.empty()) {
    return;
  }
  if (blocks.empty() || blocks.back().address + blocks.back().data.size() != address) {
    blocks.push_back({address, {}});
  }
  blocks.back().data.insert(blocks.back().data.end(), bytes.begin(), bytes.end());
}

// The first instruction of the programs people wrote: clearing registers from R(0) or R(1), LDI, LBR, REQ, DIS, NOP,
// OUT.
[[nodiscard]] bool begins_like_code(std::uint8_t first) {
  constexpr std::array<std::uint8_t, 9> kFirst = {0x90, 0x91, 0xF8, 0xC0, 0x7A, 0x71, 0xC4, 0x64, 0xE0};
  return std::find(kFirst.begin(), kFirst.end(), first) != kFirst.end();
}

} // namespace

std::size_t CosmacProgram::end() const {
  std::size_t last = 0;
  for (const CosmacBlock& block : blocks) {
    last = std::max(last, block.address + block.data.size());
  }
  return last;
}

bool is_cosmac_hex(std::span<const std::uint8_t> image) {
  constexpr std::size_t kShortest = 5; // ":0000"
  if (image.size() < kShortest || image[0] != ':') {
    return false;
  }
  return std::all_of(image.begin() + 1, image.begin() + kShortest,
                     [](std::uint8_t byte) { return hex_digit(static_cast<char>(byte)) >= 0; });
}

std::vector<CosmacBlock> read_cosmac_hex(std::span<const std::uint8_t> image) {
  constexpr std::size_t kAddressDigits = 4;
  constexpr std::size_t kRecordOverhead = 5; // count, address, type and checksum
  std::vector<CosmacBlock> blocks;
  const std::string text(image.begin(), image.end());
  std::size_t at = 0;
  while (at < text.size()) {
    const std::size_t end = std::min(text.find_first_of("\r\n", at), text.size());
    const std::string_view line(text.data() + at, end - at);
    at = end + 1;
    if (line.empty() || line[0] != ':') {
      continue; // a comment, or the blank after a line
    }
    const auto digits = digits_of(line.substr(1));
    if (!digits) {
      throw std::runtime_error("This HEX file has a line that isn't hexadecimal.");
    }
    const bool listing = line.size() > kAddressDigits + 1 && line[kAddressDigits + 1] == ' ';
    if (listing) {
      std::uint16_t address = 0;
      for (std::size_t index = 0; index < kAddressDigits; ++index) {
        address = static_cast<std::uint16_t>((address << 4) | (*digits)[index]);
      }
      std::vector<std::uint8_t> bytes;
      for (std::size_t index = kAddressDigits; index + 1 < digits->size(); index += 2) {
        bytes.push_back(static_cast<std::uint8_t>(((*digits)[index] << 4) | (*digits)[index + 1]));
      }
      append(blocks, address, bytes);
      continue;
    }
    std::vector<std::uint8_t> record;
    for (std::size_t index = 0; index + 1 < digits->size(); index += 2) {
      record.push_back(static_cast<std::uint8_t>(((*digits)[index] << 4) | (*digits)[index + 1]));
    }
    if (record.size() < kRecordOverhead || record.size() < kRecordOverhead + record[0]) {
      throw std::runtime_error("This HEX file has a record that is cut short.");
    }
    const std::uint8_t type = record[3];
    if (type == 1) {
      break; // the end record
    }
    if (type == 0) {
      const auto address = static_cast<std::uint16_t>((record[1] << 8) | record[2]);
      append(blocks, address, std::span(record).subspan(4, record[0]));
    }
  }
  if (blocks.empty()) {
    throw std::runtime_error("This HEX file has no bytes in it.");
  }
  return blocks;
}

CosmacProgram read_cosmac_program(std::span<const std::uint8_t> image, std::string_view name) {
  if (image.empty()) {
    throw std::runtime_error("This program file is empty.");
  }
  const std::string extension = extension_of(name);
  if (is_cosmac_hex(image)) {
    return {CosmacProgramKind::MachineCode, read_cosmac_hex(image)};
  }
  CosmacProgram program;
  std::uint16_t start = 0;
  if (extension == "c8x") {
    program.kind = CosmacProgramKind::Chip8X;
    start = kChip8XStart;
  } else if (extension == "ch8" || extension == "c8" || (extension == "bin" && !begins_like_code(image[0]))) {
    program.kind = CosmacProgramKind::Chip8;
    start = kChip8Start;
  }
  if (start + image.size() > kMemorySize) {
    throw std::runtime_error("This program is longer than the machine's memory.");
  }
  program.blocks.push_back({start, {image.begin(), image.end()}});
  return program;
}

} // namespace vitrine::devices
