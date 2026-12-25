// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/memory_image/memory_image.h"

#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vitrine::devices {
namespace {

// A file as lines without their spaces at either end, the empty ones left out.
std::vector<std::string_view> lines_of(std::span<const std::uint8_t> file) {
  const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
  constexpr std::string_view kBlank = " \t\x7F"; // a punched tape has runs of nulls and rubouts
  constexpr std::string_view kLineEnd = "\r\n\x1A";
  std::vector<std::string_view> lines;
  std::size_t at = 0;
  while (at < text.size()) {
    const std::size_t end = std::min(text.find_first_of(kLineEnd, at), text.size());
    std::string_view line = text.substr(at, end - at);
    const auto blank = [&](char character) {
      return character == '\0' || kBlank.find(character) != std::string_view::npos;
    };
    while (!line.empty() && blank(line.front())) {
      line.remove_prefix(1);
    }
    while (!line.empty() && blank(line.back())) {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      lines.push_back(line);
    }
    at = end + 1;
  }
  return lines;
}

int digit_value(char character) {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  if (character >= 'A' && character <= 'F') {
    return character - 'A' + 10;
  }
  if (character >= 'a' && character <= 'f') {
    return character - 'a' + 10;
  }
  return -1;
}

// The bytes of a run of digits, two to a byte; nothing if anything else is in it.
std::optional<std::vector<std::uint8_t>> bytes_of(std::string_view digits) {
  if (digits.size() % 2 != 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> bytes;
  for (std::size_t at = 0; at < digits.size(); at += 2) {
    const int high = digit_value(digits[at]);
    const int low = digit_value(digits[at + 1]);
    if (high < 0 || low < 0) {
      return std::nullopt;
    }
    bytes.push_back(static_cast<std::uint8_t>((high << 4) | low));
  }
  return bytes;
}

std::uint16_t big_endian(std::span<const std::uint8_t> bytes, std::size_t at) {
  return static_cast<std::uint16_t>((bytes[at] << 8) | bytes[at + 1]);
}

void append(MemoryImage& image, std::uint16_t address, std::span<const std::uint8_t> data) {
  if (data.empty()) {
    return;
  }
  if (image.blocks.empty() || image.blocks.back().address + image.blocks.back().data.size() != address) {
    image.blocks.push_back({address, {}});
  }
  auto& block = image.blocks.back().data;
  block.insert(block.end(), data.begin(), data.end());
}

[[noreturn]] void broken(std::size_t line, const char* what) {
  throw std::runtime_error("Line " + std::to_string(line + 1) + " of the program is broken: " + what);
}

// A record's bytes: those its first one counts, `extra` more, and whatever follows them ignored.
std::vector<std::uint8_t> record(std::string_view line, std::size_t number, std::size_t extra) {
  const auto count = line.size() >= 3 ? bytes_of(line.substr(1, 2)) : std::nullopt;
  if (!count) {
    broken(number, "it has no length");
  }
  const std::size_t length = (*count)[0] + extra;
  const auto bytes = line.size() >= 1 + 2 * length ? bytes_of(line.substr(1, 2 * length)) : std::nullopt;
  if (!bytes) {
    broken(number, "it is too short, or not all hexadecimal");
  }
  return *bytes;
}

MemoryImage read_intel_hex(std::span<const std::uint8_t> file) {
  constexpr std::size_t kOverhead = 5; // the length, the address, the type and the checksum
  constexpr std::size_t kData = 4;
  enum Type { kDataRecord = 0, kEndRecord = 1, kSegment = 2, kSegmentStart = 3, kLinear = 4, kLinearStart = 5 };
  MemoryImage image;
  const auto lines = lines_of(file);
  for (std::size_t number = 0; number < lines.size(); ++number) {
    if (lines[number].front() != ':') {
      continue;
    }
    const auto bytes = record(lines[number], number, kOverhead);
    if ((std::accumulate(bytes.begin(), bytes.end(), 0) & 0xFF) != 0) {
      broken(number, "its checksum is wrong");
    }
    const std::uint16_t address = big_endian(bytes, 1);
    const auto data = std::span(bytes).subspan(kData, bytes[0]);
    switch (bytes[3]) {
    case kDataRecord:
      append(image, address, data);
      break;
    case kEndRecord:
      if (address != 0) {
        image.start = address;
      }
      return image;
    case kSegmentStart:
    case kLinearStart:
      if (data.size() == 4) {
        image.start = big_endian(data, 2);
      }
      break;
    case kSegment:
    case kLinear:
      if (std::ranges::any_of(data, [](std::uint8_t value) { return value != 0; })) {
        broken(number, "it is for memory above 64K");
      }
      break;
    default:
      broken(number, "it is of an unknown type");
    }
  }
  return image;
}

MemoryImage read_mos_paper_tape(std::span<const std::uint8_t> file) {
  constexpr std::size_t kOverhead = 5; // the length, the address and the checksum's two bytes
  constexpr std::size_t kData = 3;
  MemoryImage image;
  const auto lines = lines_of(file);
  for (std::size_t number = 0; number < lines.size(); ++number) {
    if (lines[number].front() != ';') {
      continue;
    }
    const auto bytes = record(lines[number], number, kOverhead);
    if (bytes[0] == 0) {
      break; // the last record counts the others
    }
    const auto sum = std::accumulate(bytes.begin(), bytes.end() - 2, 0);
    if (static_cast<std::uint16_t>(sum) != big_endian(bytes, bytes.size() - 2)) {
      broken(number, "its checksum is wrong");
    }
    append(image, big_endian(bytes, 1), std::span(bytes).subspan(kData, bytes[0]));
  }
  return image;
}

// One line of a dump: its address and its bytes, up to the first word that isn't a byte (a disassembly, a comment).
std::optional<MemoryBlock> dump_line(std::string_view line) {
  constexpr std::size_t kAddressDigits = 4;
  if (line.size() < kAddressDigits) {
    return std::nullopt;
  }
  const auto address = bytes_of(line.substr(0, kAddressDigits));
  if (!address) {
    return std::nullopt;
  }
  line.remove_prefix(kAddressDigits);
  if (line.empty() || (line.front() != ':' && line.front() != ' ' && line.front() != '\t' && line.front() != '-')) {
    return std::nullopt;
  }
  line.remove_prefix(1);
  MemoryBlock block{big_endian(*address, 0), {}};
  while (true) {
    const std::size_t start = line.find_first_not_of(" \t");
    if (start == std::string_view::npos) {
      break;
    }
    const std::size_t end = std::min(line.find_first_of(" \t", start), line.size());
    const auto value = end - start == 2 ? bytes_of(line.substr(start, 2)) : std::nullopt;
    if (!value) {
      break;
    }
    block.data.push_back((*value)[0]);
    line.remove_prefix(end);
  }
  return block.data.empty() ? std::nullopt : std::optional(block);
}

MemoryImage read_hex_dump(std::span<const std::uint8_t> file) {
  MemoryImage image;
  for (const std::string_view line : lines_of(file)) {
    if (const auto block = dump_line(line)) {
      append(image, block->address, block->data);
    }
  }
  return image;
}

bool starts_with_record(std::span<const std::uint8_t> file, char mark) {
  constexpr std::size_t kLook = 4096;
  const auto lines = lines_of(file.first(std::min(file.size(), kLook)));
  const auto first = std::ranges::find_if(lines, [mark](std::string_view line) { return line.front() == mark; });
  if (first == lines.end() || first - lines.begin() > 4) {
    return false;
  }
  constexpr std::size_t kShortest = 1 + 2 * 5; // a last record
  return first->size() >= kShortest && bytes_of(first->substr(1, kShortest - 1)).has_value();
}

} // namespace

std::size_t MemoryImage::size() const {
  return std::accumulate(blocks.begin(), blocks.end(), std::size_t{0},
                         [](std::size_t sum, const MemoryBlock& block) { return sum + block.data.size(); });
}

bool is_intel_hex(std::span<const std::uint8_t> file) { return starts_with_record(file, ':'); }
bool is_mos_paper_tape(std::span<const std::uint8_t> file) { return starts_with_record(file, ';'); }

bool is_hex_dump(std::span<const std::uint8_t> file) {
  const bool text = std::ranges::all_of(file, [](std::uint8_t value) {
    return (value >= 0x20 && value < 0x7F) || value == '\r' || value == '\n' || value == '\t' || value == 0x1A;
  });
  if (!text || is_intel_hex(file) || is_mos_paper_tape(file)) {
    return false;
  }
  const auto lines = lines_of(file);
  const auto dumped = std::ranges::count_if(lines, [](std::string_view line) { return dump_line(line).has_value(); });
  return dumped > 0 && static_cast<std::size_t>(dumped) * 2 >= lines.size();
}

bool is_memory_image(std::span<const std::uint8_t> file) {
  return is_intel_hex(file) || is_mos_paper_tape(file) || is_hex_dump(file);
}

MemoryImage read_memory_image(std::span<const std::uint8_t> file) {
  MemoryImage image = is_intel_hex(file)        ? read_intel_hex(file)
                      : is_mos_paper_tape(file) ? read_mos_paper_tape(file)
                                                : read_hex_dump(file);
  if (image.blocks.empty()) {
    throw std::runtime_error("There is no program in this file: Intel HEX, MOS paper tape or a hexadecimal dump is "
                             "expected.");
  }
  return image;
}

} // namespace vitrine::devices
