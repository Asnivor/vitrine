// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0
//               src/lib/formats/adam_cas.cpp (the Digital Data Pack phase-encoded waveform and .ddp layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/bus/adamnet/ddp_image.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

namespace {

constexpr std::size_t kImageSize = 0x40000; // 256K: two 128K tracks
constexpr std::size_t kBlock = 0x400;
constexpr std::size_t kLeadingBytes = 2753;
constexpr int kBlocks = 131; // 128 data blocks plus the three at 128-130

std::uint8_t at(const std::vector<std::uint8_t>& image, std::size_t offset) {
  return offset < image.size() ? image[offset] : std::uint8_t{0};
}

} // namespace

DdpImage::DdpImage(std::span<const std::uint8_t> data) {
  raw_.assign(data.begin(), data.end());
  raw_.resize(std::max<std::size_t>(raw_.size(), kImageSize), 0);
  build_channel(0, raw_);
  build_channel(1, raw_);
}

// The bytes MAME's coladam_ddp_load feeds the two cassette channels, in tape order.
std::vector<std::uint8_t> DdpImage::track_bytes(const std::vector<std::uint8_t>& raw, int channel) {
  std::vector<std::uint8_t> out;
  out.reserve(kLeadingBytes + static_cast<std::size_t>(kBlocks) * 2004);
  out.insert(out.end(), kLeadingBytes, 0);
  for (int block = 0; block < kBlocks; ++block) {
    // Where the block's 1K of data lies in the .ddp image (adam_cas.cpp's two track layouts).
    std::size_t offset = 0;
    if (channel == 0) {
      offset = block < 128 ? 0x20000 + kBlock * static_cast<std::size_t>(block)
                           : 0x3f400 + kBlock * static_cast<std::size_t>(block - 128);
    } else if (block < 64) {
      offset = 0x10000 + kBlock * static_cast<std::size_t>(block);
    } else if (block < 128) {
      offset = kBlock * static_cast<std::size_t>(block - 64);
    } else {
      offset = 0x0f400 + kBlock * static_cast<std::size_t>(block - 128);
    }
    std::array<std::uint8_t, kBlock> buffer{};
    for (std::size_t i = 0; i < kBlock; ++i) {
      buffer[i] = at(raw, offset + i);
    }
    // The HE-type block header and its sum, then the data, its sum-16 and the sync run (adam_cas.cpp).
    const std::uint8_t header[10] = {
        0x16, 0x48, 0x45, 0x00, static_cast<std::uint8_t>(block), 0xff, static_cast<std::uint8_t>(0xff - block),
        0x00, 0x80, 0xf4};
    out.insert(out.end(), std::begin(header), std::end(header));
    out.insert(out.end(), 21, 0x00);
    out.push_back(0x16);
    int checksum = 0;
    for (const std::uint8_t byte : buffer) {
      checksum += byte;
    }
    out.insert(out.end(), buffer.begin(), buffer.end());
    out.insert(out.end(), 21, 0x00);
    out.push_back(0x16);
    out.push_back(static_cast<std::uint8_t>((checksum & 0xff00) >> 8));
    out.push_back(static_cast<std::uint8_t>(checksum & 0xff));
    out.insert(out.end(), 922, 0xaa);
    out.push_back(0x00);
    out.push_back(0x00);
  }
  return out;
}

void DdpImage::build_channel(int channel, const std::vector<std::uint8_t>& raw) {
  const auto bytes = track_bytes(raw, channel);
  auto& bits = bits_[static_cast<std::size_t>(channel)];
  auto& signs = start_sign_[static_cast<std::size_t>(channel)];
  bits.reserve(bytes.size() * 8);
  signs.reserve(bytes.size() * 8);
  // prev_sign starts at -1, as adam_cas.cpp's coladam_ddp_load does; the sample is -amplitude * prev_sign.
  int prev_sign = -1;
  for (const std::uint8_t byte : bytes) {
    for (int i = 7; i >= 0; --i) {
      const bool one = ((byte >> i) & 1) != 0;
      bits.push_back(one ? 1 : 0);
      signs.push_back(static_cast<std::int8_t>(-prev_sign));
      if (!one) {
        prev_sign = -prev_sign;
      }
    }
  }
}

bool DdpImage::read_bit(int channel, std::int64_t ticks) const {
  const auto& bits = bits_[static_cast<std::size_t>(channel & 1)];
  if (ticks < 0 || bits.empty()) {
    return false;
  }
  const auto cell = static_cast<std::size_t>(ticks / kCellTicks);
  if (cell >= bits.size()) {
    return false;
  }
  int sign = start_sign_[static_cast<std::size_t>(channel & 1)][cell];
  if (bits[cell] != 0 && (ticks % kCellTicks) >= kOneMidTicks) {
    sign = -sign;
  }
  return sign < 0;
}

std::int64_t DdpImage::length_ticks(int channel) const {
  return static_cast<std::int64_t>(bits_[static_cast<std::size_t>(channel & 1)].size()) * kCellTicks;
}

} // namespace vitrine::devices
