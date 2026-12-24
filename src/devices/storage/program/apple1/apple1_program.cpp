// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/apple1/apple1_program.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::string_view kLoad = "LOAD:";
constexpr std::string_view kData = "DATA:";
constexpr std::size_t kAddressAt = kLoad.size();
constexpr std::size_t kDataAt = kAddressAt + 2;
constexpr std::size_t kHeaderSize = kDataAt + kData.size();
constexpr std::size_t kMemory = 0x10000;
constexpr std::size_t kLongestText = 512 * 1024;
constexpr std::uint8_t kBackslash = '\\'; // what the monitor shows when it starts: a listing copied from it has it

bool holds(std::span<const std::uint8_t> image, std::size_t at, std::string_view text) {
  return image.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), image.begin() + static_cast<std::ptrdiff_t>(at));
}

int hex_digit(std::uint8_t character) {
  if (character >= '0' && character <= '9') {
    return character - '0';
  }
  const int letter = character | 0x20;
  return letter >= 'a' && letter <= 'f' ? letter - 'a' + 10 : -1;
}

Apple1Program read_snapshot(std::span<const std::uint8_t> image) {
  const auto load = static_cast<std::uint16_t>((image[kAddressAt] << 8) | image[kAddressAt + 1]);
  const auto data = image.subspan(kHeaderSize);
  if (data.empty() || load + data.size() > kMemory) {
    throw std::runtime_error("This Apple 1 snapshot is empty, or longer than the memory");
  }
  Apple1Program program;
  program.blocks.push_back({load, {data.begin(), data.end()}});
  return program;
}

// The monitor's own grammar: a number before ":" is an address, one after it a byte for the next place, and "R" runs
// from the last address. It takes a number's last digits, however many there are.
class TextReader {
public:
  Apple1Program read(std::span<const std::uint8_t> text) {
    for (const std::uint8_t character : text) {
      take(character);
    }
    finish_number();
    if (program_.blocks.empty()) {
      throw std::runtime_error("There is no program in this text: it needs lines like \"0300: A9 00\"");
    }
    return std::move(program_);
  }

private:
  void take(std::uint8_t character) {
    const int digit = hex_digit(character);
    if (digit >= 0) {
      number_ = (number_ << 4 | static_cast<std::uint32_t>(digit)) & 0xFFFF;
      has_number_ = true;
    } else if (character == ':') {
      if (has_number_) {
        next_ = number_;
        has_number_ = false;
        number_ = 0;
        fresh_ = true;
      }
      storing_ = true;
    } else if (character == 'R' || character == 'r') {
      if (has_number_) {
        program_.run = static_cast<std::uint16_t>(number_);
      }
      has_number_ = false;
      number_ = 0;
      storing_ = false;
    } else if (character == '\n' || character == '\r') {
      finish_number();
      storing_ = false;
    } else if (character == ' ' || character == '\t' || character == 0x1A || character == kBackslash) {
      finish_number();
    } else {
      throw std::runtime_error("This isn't text for the Apple 1's monitor");
    }
  }

  void finish_number() {
    if (has_number_ && storing_) {
      if (next_ >= kMemory) {
        throw std::runtime_error("This Apple 1 program runs past the end of the memory");
      }
      if (fresh_ || program_.blocks.empty()) {
        start_block();
      }
      program_.blocks.back().data.push_back(static_cast<std::uint8_t>(number_ & 0xFF));
      ++next_;
    }
    has_number_ = false;
    number_ = 0;
  }

  void start_block() {
    fresh_ = false;
    if (!program_.blocks.empty()) {
      const auto& last = program_.blocks.back();
      if (last.load + last.data.size() == next_) {
        return; // this line goes on where the one before ended
      }
    }
    program_.blocks.push_back({static_cast<std::uint16_t>(next_), {}});
  }

  Apple1Program program_;
  std::uint32_t number_ = 0;
  std::size_t next_ = 0;
  bool has_number_ = false;
  bool storing_ = false;
  bool fresh_ = false; // an address has just been given
};

// Intel HEX: lines of ":", a count, an address, a type, the data and a checksum, all in pairs of digits. The monitor's
// text never begins with a colon, which would have no address to go on from.
constexpr std::uint8_t kHexData = 0;
constexpr std::uint8_t kHexEnd = 1;
constexpr std::size_t kHexOverhead = 5; // the bytes of a line that aren't data

bool is_intel_hex(std::span<const std::uint8_t> text) {
  const auto first = std::find_if(text.begin(), text.end(), [](std::uint8_t c) { return c > ' '; });
  return first != text.end() && *first == ':';
}

std::vector<std::uint8_t> hex_line(std::span<const std::uint8_t> digits) {
  std::vector<std::uint8_t> bytes;
  std::uint8_t sum = 0;
  for (std::size_t at = 0; at + 1 < digits.size(); at += 2) {
    const int high = hex_digit(digits[at]);
    const int low = hex_digit(digits[at + 1]);
    if (high < 0 || low < 0) {
      throw std::runtime_error("This Intel HEX file has something other than digits in it");
    }
    bytes.push_back(static_cast<std::uint8_t>(high << 4 | low));
    sum = static_cast<std::uint8_t>(sum + bytes.back());
  }
  if (digits.size() % 2 != 0 || bytes.size() < kHexOverhead || bytes.size() != bytes[0] + kHexOverhead || sum != 0) {
    throw std::runtime_error("This Intel HEX file has a line that is damaged");
  }
  return bytes;
}

Apple1Program read_intel_hex(std::span<const std::uint8_t> text) {
  Apple1Program program;
  for (auto at = text.begin(); at != text.end();) {
    if (*at != ':') {
      ++at;
      continue;
    }
    const auto end = std::find_if(++at, text.end(), [](std::uint8_t c) { return c <= ' '; });
    const auto line = hex_line({at, end});
    at = end;
    if (line[3] == kHexEnd) {
      break;
    }
    if (line[3] != kHexData) {
      continue; // the addresses of larger machines
    }
    const auto load = static_cast<std::size_t>(line[1] << 8 | line[2]);
    const std::span data(line.data() + kHexOverhead - 1, line[0]);
    if (load + data.size() > kMemory) {
      throw std::runtime_error("This Apple 1 program runs past the end of the memory");
    }
    if (program.blocks.empty() || program.blocks.back().load + program.blocks.back().data.size() != load) {
      program.blocks.push_back({static_cast<std::uint16_t>(load), {}});
    }
    auto& block = program.blocks.back().data;
    block.insert(block.end(), data.begin(), data.end());
  }
  if (program.blocks.empty()) {
    throw std::runtime_error("There is no program in this Intel HEX file");
  }
  return program;
}

} // namespace

bool is_apple1_snapshot(std::span<const std::uint8_t> image) {
  return image.size() > kHeaderSize && holds(image, 0, kLoad) && holds(image, kDataAt, kData);
}

Apple1Program read_apple1_program(std::span<const std::uint8_t> image) {
  if (is_apple1_snapshot(image)) {
    return read_snapshot(image);
  }
  if (image.size() > kLongestText) {
    throw std::runtime_error("This isn't a program for the Apple 1");
  }
  return is_intel_hex(image) ? read_intel_hex(image) : TextReader().read(image);
}

} // namespace vitrine::devices
