// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace vitrine {

// What MD5 and SHA-256 have in common: they take a file in blocks of 64 bytes, and at its end a 1 bit, zeros and the
// length in bits. `block` is called with each.
class HashBlocks {
public:
  template <class Block> void add(std::span<const std::byte> data, const Block& block) {
    length_ += data.size();
    while (!data.empty()) {
      const std::size_t take = std::min(data.size(), buffer_.size() - buffered_);
      std::memcpy(buffer_.data() + buffered_, data.data(), take);
      buffered_ += take;
      data = data.subspan(take);
      if (buffered_ == buffer_.size()) {
        block(buffer_.data());
        buffered_ = 0;
      }
    }
  }
  template <class Block> void end(bool high_byte_first, const Block& block) {
    constexpr std::size_t kLengthAt = 56;
    const std::uint64_t bits = length_ * 8;
    std::array<std::byte, 72> tail{std::byte{0x80}};
    std::size_t size = 1;
    while ((buffered_ + size) % buffer_.size() != kLengthAt) {
      ++size;
    }
    for (std::size_t number = 0; number < 8; ++number) {
      tail[size + number] = static_cast<std::byte>(bits >> 8 * (high_byte_first ? 7 - number : number));
    }
    add(std::span(tail).first(size + 8), block);
  }

private:
  std::array<std::uint8_t, 64> buffer_{};
  std::size_t buffered_ = 0;
  std::uint64_t length_ = 0; // bytes
};

} // namespace vitrine
