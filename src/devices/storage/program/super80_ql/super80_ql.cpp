// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/super80_ql/super80_ql.h"

#include <stdexcept>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kHeaderByte = 0xFD;
constexpr std::uint8_t kNameEnd = 0x1A;
constexpr std::size_t kFirstHeaderBytes = 7; // FD 00 80 00 00 F9 01 in the files seen

} // namespace

bool is_super80_quickload(std::span<const std::uint8_t> data) {
  return data.size() >= kFirstHeaderBytes + 7 && data[0] == kHeaderByte && data[1] == 0x00;
}

QuickloadImage read_super80_quickload(std::span<const std::uint8_t> data) {
  if (!is_super80_quickload(data)) {
    throw std::runtime_error("Not a Super-80 quickload file");
  }
  std::size_t pos = kFirstHeaderBytes;
  while (pos < data.size() && data[pos] != kNameEnd) {
    ++pos;
  }
  if (pos >= data.size()) {
    throw std::runtime_error("The quickload file has no end to its name");
  }
  QuickloadImage image;
  image.name.assign(reinterpret_cast<const char*>(data.data() + kFirstHeaderBytes), pos - kFirstHeaderBytes);
  ++pos;
  if (pos + 6 > data.size()) {
    throw std::runtime_error("The quickload file ends inside its header");
  }
  // pos..pos+3: the start address, zero in every image this format makes; pos+4..pos+5: the last address.
  const auto last = static_cast<std::size_t>(data[pos + 4] | (data[pos + 5] << 8));
  pos += 6;
  const std::size_t length = last + 1;
  if (pos + length > data.size()) {
    throw std::runtime_error("The quickload file ends before its image does");
  }
  image.memory.assign(data.begin() + static_cast<std::ptrdiff_t>(pos),
                      data.begin() + static_cast<std::ptrdiff_t>(pos + length));
  return image;
}

} // namespace vitrine::devices
