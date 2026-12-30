// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/firmware/known_crc32.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <system_error>

namespace vitrine::host {

namespace {

struct Sum {
  std::uint64_t sha1; // its first 8 bytes
  std::uint32_t crc32;
};

constexpr Sum kSums[] = {
#include "host/firmware/crc32.inl"
};

} // namespace

std::string known_crc32(std::string_view sha1) {
  constexpr std::size_t kDigits = 16;
  std::uint64_t start = 0;
  if (sha1.size() < kDigits || std::from_chars(sha1.data(), sha1.data() + kDigits, start, 16).ec != std::errc{}) {
    return {};
  }
  const auto* const found = std::ranges::lower_bound(kSums, start, {}, &Sum::sha1);
  if (found == std::end(kSums) || found->sha1 != start) {
    return {};
  }
  char text[9];
  std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(found->crc32));
  return text;
}

} // namespace vitrine::host
