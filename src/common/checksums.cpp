// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "common/checksums.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vitrine {
namespace {

template <class Bytes> [[nodiscard]] std::string hex(const Bytes& bytes) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text;
  for (const std::uint8_t byte : bytes) {
    text += kDigits[byte >> 4];
    text += kDigits[byte & 15];
  }
  return text;
}

} // namespace

bool Checksums::has(std::string_view text) const {
  const auto same = [&](const std::string& sum) {
    return !sum.empty() && std::ranges::equal(sum, text, {}, {}, [](char letter) {
      return letter >= 'A' && letter <= 'F' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
  };
  return same(crc32) || same(md5) || same(sha1) || same(sha256);
}

void ChecksumMaker::add(std::span<const std::byte> data) {
  constexpr std::size_t kPart = 65536; // which stays in the processor's cache for all four
  while (!data.empty()) {
    const auto part = data.first(std::min(kPart, data.size()));
    crc32_.update({reinterpret_cast<const std::uint8_t*>(part.data()), part.size()});
    md5_.update(part);
    sha1_.update(part);
    sha256_.update(part);
    data = data.subspan(part.size());
  }
}

Checksums ChecksumMaker::finish() {
  const std::uint32_t crc = crc32_.value();
  const std::array<std::uint8_t, 4> bytes{static_cast<std::uint8_t>(crc >> 24), static_cast<std::uint8_t>(crc >> 16),
                                          static_cast<std::uint8_t>(crc >> 8), static_cast<std::uint8_t>(crc)};
  return {hex(bytes), hex(md5_.digest()), hex(sha1_.digest()), hex(sha256_.digest())};
}

Checksums checksums(std::span<const std::byte> data) {
  ChecksumMaker maker;
  maker.add(data);
  return maker.finish();
}

} // namespace vitrine
