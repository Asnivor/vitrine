// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/misc/3do.cpp (how Madam places the memory), license BSD-3-Clause,
// copyright-holders Angelo Salese, Wilbert Pol

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::threedo {

// The 3DO's 3M: two sets of DRAM and one of video RAM, of 1M each. Madam puts them one after the other from address 0,
// each as large as it was told that it is. A set told larger than it is shows again and again.
//
// Words are kept little-endian, as devices::Arm32 wants them; the machine itself is big-endian.
class Memory {
public:
  static constexpr std::uint32_t kMegabyte = 0x100000;
  static constexpr std::uint32_t kSpace = 16 * kMegabyte;

  Memory() : bytes_(std::size_t{3} * kMegabyte) { configure(0x29); }

  // Bits 5 and 6 the first set's size (none, 1M, 4M, 16M), 3 and 4 the second's, 0 to 2 the video RAM's megabytes.
  void configure(std::uint32_t setting) {
    constexpr std::array<int, 4> kSizes{0, 1, 4, 16};
    const int first = kSizes[setting >> 5 & 3];
    const int second = kSizes[setting >> 3 & 3];
    const int video = static_cast<int>(setting & 7);
    blocks_.fill(nullptr);
    int block = 0;
    const int most = static_cast<int>(blocks_.size()) - video;
    for (; block < first + second && block < most; ++block) {
      blocks_[static_cast<std::size_t>(block)] = bytes_.data() + (block < first ? 0U : kMegabyte);
    }
    if (video > 0)
      blocks_[static_cast<std::size_t>(block)] = video_ram().data();
  }

  // The megabyte that an address is in, or nullptr.
  [[nodiscard]] std::uint8_t* block(std::uint32_t address) const { return blocks_[address >> 20 & 15]; }

  [[nodiscard]] std::uint32_t read(std::uint32_t address) const {
    const std::uint8_t* at = block(address);
    if (at == nullptr)
      return 0;
    at += address & 0xFFFFC;
    return at[0] | at[1] << 8 | at[2] << 16 | static_cast<std::uint32_t>(at[3]) << 24;
  }
  void write(std::uint32_t address, std::uint32_t value) {
    std::uint8_t* at = block(address);
    if (at == nullptr)
      return;
    at += address & 0xFFFFC;
    for (int i = 0; i < 4; ++i)
      at[i] = static_cast<std::uint8_t>(value >> 8 * i & 0xFF);
  }
  [[nodiscard]] std::uint16_t read_half(std::uint32_t address) const {
    const std::uint8_t* at = block(address);
    if (at == nullptr)
      return 0;
    at += (address & 0xFFFFE) ^ 2;
    return static_cast<std::uint16_t>(at[0] | at[1] << 8);
  }
  void write_half(std::uint32_t address, std::uint16_t value) {
    std::uint8_t* at = block(address);
    if (at == nullptr)
      return;
    at += (address & 0xFFFFE) ^ 2;
    at[0] = static_cast<std::uint8_t>(value & 0xFF);
    at[1] = static_cast<std::uint8_t>(value >> 8);
  }

  [[nodiscard]] std::span<std::uint8_t> bytes() { return bytes_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return std::span(bytes_).last(kMegabyte); }

private:
  std::vector<std::uint8_t> bytes_;
  std::array<std::uint8_t*, 16> blocks_{};
};

} // namespace vitrine::cores::threedo
