// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/intel_hex/intel_hex.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <numeric>
#include <string_view>
#include <system_error>
#include <utility>

namespace vitrine::devices {
namespace {

// A line's bytes after its colon, or nothing.
std::optional<std::vector<std::uint8_t>> line_bytes(std::string_view digits) {
  if (digits.size() % 2 != 0) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> bytes(digits.size() / 2);
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    const char* first = digits.data() + index * 2;
    const auto result = std::from_chars(first, first + 2, bytes[index], 16);
    if (result.ec != std::errc{} || result.ptr != first + 2) {
      return std::nullopt;
    }
  }
  return bytes;
}

} // namespace

std::uint16_t IntelHex::lowest() const {
  const auto part = std::ranges::min_element(parts, {}, &Part::address);
  return part != parts.end() ? part->address : std::uint16_t{0};
}

std::optional<IntelHex> read_intel_hex(std::span<const std::uint8_t> image) {
  constexpr std::size_t kHeader = 4; // the length, the address and the type
  constexpr std::uint8_t kData = 0;
  constexpr std::uint8_t kEnd = 1;
  std::string_view text(reinterpret_cast<const char*>(image.data()), image.size());
  IntelHex hex;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find_first_of("\r\n"), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (!line.starts_with(':')) {
      continue;
    }
    line.remove_prefix(1);
    line = line.substr(0, line.find_last_not_of(" \t\x1A") + 1);
    const auto bytes = line_bytes(line);
    if (!bytes || bytes->size() < kHeader + 1 || bytes->size() != kHeader + 1 + bytes->front() ||
        (std::accumulate(bytes->begin(), bytes->end(), 0) & 0xFF) != 0) {
      return std::nullopt;
    }
    const auto address = static_cast<std::uint16_t>((*bytes)[1] << 8 | (*bytes)[2]);
    if ((*bytes)[3] == kEnd) {
      hex.start = address;
      break;
    }
    if ((*bytes)[3] != kData) {
      return std::nullopt;
    }
    if (hex.parts.empty() || hex.parts.back().address + hex.parts.back().bytes.size() != address) {
      hex.parts.push_back({address, {}});
    }
    auto& part = hex.parts.back().bytes;
    part.insert(part.end(), bytes->begin() + kHeader, bytes->end() - 1);
  }
  return hex.parts.empty() ? std::nullopt : std::optional(std::move(hex));
}

} // namespace vitrine::devices
