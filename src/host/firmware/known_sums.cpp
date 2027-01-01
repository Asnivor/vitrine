// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/firmware/known_sums.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <system_error>

namespace vitrine::host {

namespace {

struct Sums {
  std::uint64_t sha1; // its first 8 bytes
  std::uint32_t crc32;
  std::array<std::uint64_t, 2> md5;
  std::array<std::uint64_t, 4> sha256;
};

constexpr Sums kSums[] = {
#include "host/firmware/sums.inl"
};

constexpr std::size_t kDigits = 16; // in a number of 8 bytes

[[nodiscard]] std::string hex(std::uint64_t number, std::size_t digits) {
  std::string text(digits, '0');
  for (auto digit = text.rbegin(); digit != text.rend(); ++digit) {
    *digit = "0123456789abcdef"[number & 15];
    number >>= 4;
  }
  return text;
}
template <std::size_t kCount>
[[nodiscard]] std::string hex(const std::array<std::uint64_t, kCount>& numbers) {
  if (numbers == std::array<std::uint64_t, kCount>{}) {
    return {};
  }
  std::string text;
  for (const std::uint64_t number : numbers) {
    text += hex(number, kDigits);
  }
  return text;
}

} // namespace

Checksums known_sums(std::string_view sha1) {
  Checksums sums;
  sums.sha1 = sha1;
  std::uint64_t start = 0;
  if (sha1.size() < kDigits || std::from_chars(sha1.data(), sha1.data() + kDigits, start, 16).ec != std::errc{}) {
    return sums;
  }
  const auto* const found = std::ranges::lower_bound(kSums, start, {}, &Sums::sha1);
  if (found != std::end(kSums) && found->sha1 == start) {
    sums.crc32 = hex(found->crc32, kDigits / 2);
    sums.md5 = hex(found->md5);
    sums.sha256 = hex(found->sha256);
  }
  return sums;
}

} // namespace vitrine::host
