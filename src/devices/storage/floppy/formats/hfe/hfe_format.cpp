// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// HxC Floppy Emulator HFE v1/v2 ("HXCPICFE"): each track a raw cell bitstream (clock and data),
// LSB first - how MfmTrack packs cells - with the two sides in alternating 256-byte halves of
// 512-byte blocks. Loading is de-interleaving, plus marking runs with no flux weak; the controller
// finds the sync marks.
// HFE v3 ("HXCHFEV3") adds an opcode stream and is not read.

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::size_t kHeaderSize = 512;
constexpr std::size_t kBlockSize = 512;
constexpr std::size_t kSideHalf = 256;

bool matches(std::span<const std::uint8_t> d, std::string_view sig) {
  return d.size() >= kHeaderSize && std::equal(sig.begin(), sig.end(), d.begin());
}

std::size_t le16(std::span<const std::uint8_t> d, std::size_t o) { return static_cast<std::size_t>(d[o] | (d[o + 1] << 8)); }

// One side's cell bytes out of the interleaved blocks (side 0 the first 256 bytes of each block).
std::vector<std::uint8_t> deinterleave(std::span<const std::uint8_t> d, std::size_t offset, std::size_t length, int side) {
  std::vector<std::uint8_t> out;
  out.reserve(length / 2 + kSideHalf);
  std::size_t pos = offset;
  for (std::size_t remaining = length; remaining > 0;) {
    const std::size_t block = std::min(kBlockSize, remaining);
    const std::size_t start = pos + (side == 0 ? 0 : kSideHalf);
    const std::size_t skip = side == 0 ? 0 : kSideHalf;
    const std::size_t len = std::min(kSideHalf, block > skip ? block - skip : 0);
    for (std::size_t i = 0; i < len && start + i < d.size(); ++i) {
      out.push_back(d[start + i]);
    }
    pos += kBlockSize;
    remaining -= block;
  }
  return out;
}

// MFM never leaves more than three cells without a flux transition. A longer run is a stretch the
// drive reads as noise: an unwritten patch or a deliberately weak sector (XZR's protection reads one
// sector eight times and wants its bytes to differ). Its cells are marked weak, so each read draws
// new bits. A track with no transitions at all is unformatted and stays as it is.
std::vector<std::uint8_t> weak_runs(const std::vector<std::uint8_t>& cells, int count) {
  constexpr int kLongestMfmGap = 3;
  const auto cell = [&](int i) { return (cells[static_cast<std::size_t>(i >> 3)] & (1 << (i & 7))) != 0; };
  int first = 0;
  while (first < count && !cell(first)) {
    ++first;
  }
  std::vector<std::uint8_t> weak;
  if (first == count) {
    return weak;
  }
  // Walk the ring once from a transition, so a run across the index is seen whole.
  int run = 0;
  for (int step = 1; step <= count; ++step) {
    const int i = (first + step) % count;
    if (!cell(i)) {
      ++run;
      continue;
    }
    if (run > kLongestMfmGap) {
      weak.resize(cells.size());
      for (int k = 1; k <= run; ++k) {
        const int at = (i - k + count) % count;
        weak[static_cast<std::size_t>(at >> 3)] |= static_cast<std::uint8_t>(1 << (at & 7));
      }
    }
    run = 0;
  }
  return weak;
}

} // namespace

bool is_hfe(std::span<const std::uint8_t> d) { return matches(d, "HXCPICFE"); }
bool is_hfe_v3(std::span<const std::uint8_t> d) { return matches(d, "HXCHFEV3"); }

FluxDisk flux_from_hfe(std::span<const std::uint8_t> d) {
  if (is_hfe_v3(d)) {
    throw DiskFormatError("HFE v3 images are not supported (convert to HFE v1)");
  }
  if (!is_hfe(d)) {
    throw DiskFormatError("not an HFE image");
  }
  const int tracks = d[0x009];
  const int sides = d[0x00A];
  const std::size_t lut = le16(d, 0x012) * kBlockSize;
  FluxDisk disk;
  disk.write_protected = d[0x014] == 0x00;  // 0x00 protected, 0xFF not
  for (int t = 0; t < tracks; ++t) {
    const std::size_t entry = lut + static_cast<std::size_t>(t) * 4;
    if (entry + 4 > d.size()) {
      break;
    }
    const std::size_t offset = le16(d, entry) * kBlockSize;
    const std::size_t length = le16(d, entry + 2);
    if (offset == 0 || length == 0 || offset > d.size()) {
      continue;
    }
    for (int side = 0; side < sides; ++side) {
      auto cells = deinterleave(d, offset, length, side);
      if (cells.empty()) {
        continue;
      }
      const int count = static_cast<int>(cells.size() * 8);
      auto weak = weak_runs(cells, count);
      disk.set_track(t, side, std::make_shared<const MfmTrack>(std::move(cells), count, std::move(weak)));
    }
  }
  return disk;
}

} // namespace vitrine::devices
