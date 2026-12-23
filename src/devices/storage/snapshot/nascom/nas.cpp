// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/nascom/nas.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vitrine::devices {

namespace {

std::optional<std::uint32_t> hexadecimal(const std::string& text, std::size_t most_digits) {
  if (text.empty() || text.size() > most_digits) {
    return std::nullopt;
  }
  std::uint32_t value = 0;
  for (const char c : text) {
    std::uint32_t digit = 0;
    if (c >= '0' && c <= '9') {
      digit = static_cast<std::uint32_t>(c - '0');
    } else if (c >= 'A' && c <= 'F') {
      digit = static_cast<std::uint32_t>(c - 'A' + 10);
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<std::uint32_t>(c - 'a' + 10);
    } else {
      return std::nullopt;
    }
    value = value << 4 | digit;
  }
  return value;
}

} // namespace

std::optional<std::vector<NasLine>> read_nas(std::span<const std::uint8_t> image) {
  std::vector<NasLine> lines;
  std::size_t at = 0;
  while (at < image.size()) {
    std::vector<std::string> words(1);
    for (; at < image.size() && image[at] != '\n' && image[at] != 0x1F; ++at) {
      const auto c = image[at];
      if (c != ' ' && c != '\t' && c != '\r' && c != 0x08) {
        words.back() += static_cast<char>(c);
      } else if (!words.back().empty()) {
        words.emplace_back();
      }
    }
    ++at;
    if (words.back().empty()) {
      words.pop_back();
    }
    const auto address = words.empty() ? std::nullopt : hexadecimal(words[0], 4);
    if (!address || words.size() < 2) {
      continue;
    }
    auto& line = lines.emplace_back();
    line.address = static_cast<std::uint16_t>(*address);
    for (std::size_t i = 1; i <= std::min<std::size_t>(8, words.size() - 1); ++i) {
      const auto byte = hexadecimal(words[i], 2);
      if (!byte) {
        return std::nullopt;
      }
      line.bytes.push_back(static_cast<std::uint8_t>(*byte));
    }
  }
  return lines.empty() ? std::nullopt : std::optional(std::move(lines));
}

} // namespace vitrine::devices
