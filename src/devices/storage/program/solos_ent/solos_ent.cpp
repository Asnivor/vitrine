// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/program/solos_ent/solos_ent.h"

#include <charconv>
#include <cstddef>
#include <string_view>

namespace vitrine::devices {
namespace {

std::string_view next_word(std::string_view& text) {
  constexpr std::string_view kSpace = " \t\r\n\x1A";
  const std::size_t begin = text.find_first_not_of(kSpace);
  if (begin == std::string_view::npos) {
    text = {};
    return {};
  }
  text.remove_prefix(begin);
  const std::string_view word = text.substr(0, text.find_first_of(kSpace));
  text.remove_prefix(word.size());
  return word;
}

std::optional<unsigned> hexadecimal(std::string_view word) {
  constexpr std::size_t kLongest = 4;
  unsigned value = 0;
  const char* end = word.data() + word.size();
  const auto result = std::from_chars(word.data(), end, value, 16);
  if (word.empty() || word.size() > kLongest || result.ec != std::errc{} || result.ptr != end) {
    return std::nullopt;
  }
  return value;
}

} // namespace

std::optional<std::vector<EntPart>> read_solos_ent(std::span<const std::uint8_t> image) {
  std::string_view text(reinterpret_cast<const char*>(image.data()), image.size());
  // SOLOS knows its commands by their first two letters
  const std::string_view command = next_word(text);
  if (!command.starts_with("EN") && !command.starts_with("en")) {
    return std::nullopt;
  }
  const auto start = hexadecimal(next_word(text));
  if (!start) {
    return std::nullopt;
  }
  std::vector<EntPart> parts;
  parts.push_back({static_cast<std::uint16_t>(*start), {}});
  for (std::string_view word = next_word(text); !word.empty(); word = next_word(text)) {
    const std::size_t slash = word.find('/');
    const bool last = slash != std::string_view::npos;
    word = word.substr(0, slash);
    if (const std::size_t colon = word.find(':'); colon != std::string_view::npos) {
      const auto address = hexadecimal(word.substr(0, colon));
      if (!address) {
        return std::nullopt;
      }
      const EntPart& part = parts.back();
      if (part.bytes.empty()) {
        parts.back().address = static_cast<std::uint16_t>(*address);
      } else if (static_cast<std::uint16_t>(part.address + part.bytes.size()) != *address) {
        parts.push_back({static_cast<std::uint16_t>(*address), {}});
      }
      word.remove_prefix(colon + 1);
    }
    if (!word.empty()) {
      const auto value = hexadecimal(word);
      if (!value) {
        return std::nullopt;
      }
      parts.back().bytes.push_back(static_cast<std::uint8_t>(*value & 0xFF));
    }
    if (last) {
      break;
    }
  }
  if (parts.back().bytes.empty()) {
    parts.pop_back();
  }
  if (parts.empty()) {
    return std::nullopt;
  }
  return parts;
}

} // namespace vitrine::devices
