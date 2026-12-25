// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/d80/d80.h"

#include <algorithm>
#include <array>
#include <numeric>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSideSize = 2083 * 256;
constexpr std::size_t kHeader = 10, kBlock = 325, kSync = 5;

// The drive's own FORMAT (DOS 2.7) leaves these after the header and, about, after the block.
constexpr std::size_t kHeaderGap = 9;

int zone_of(int track) { return track <= 39 ? 3 : track <= 53 ? 2 : track <= 64 ? 1 : 0; }

// A fifth of a second of bits, 6 MHz over 13 to 16.
std::size_t track_bytes(int track) { return 1'200'000 / static_cast<std::size_t>(16 - zone_of(track)) / 8; }

std::uint8_t sum_of(std::span<const std::uint8_t> bytes) {
  return std::accumulate(bytes.begin(), bytes.end(), std::uint8_t{0},
                         [](std::uint8_t a, std::uint8_t b) { return static_cast<std::uint8_t>(a ^ b); });
}

void put_gcr(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> raw) {
  for (std::size_t i = 0; i < raw.size(); i += 4) {
    std::array<std::uint8_t, 5> code{};
    gcr_encode4(raw.data() + i, code.data());
    out.insert(out.end(), code.begin(), code.end());
  }
}

void write_track(GcrDisk::Track& track, std::span<const std::uint8_t> sectors, int number, std::uint8_t id1,
                 std::uint8_t id2) {
  const int physical = (number - 1) % kD80Tracks + 1;
  const auto count = static_cast<std::size_t>(d80_sectors(physical));
  const auto total = track_bytes(physical);
  const auto gap = total / count - (2 * kSync + kHeader + kHeaderGap + kBlock);
  auto& out = track.bits;
  out.reserve(total);
  for (std::size_t s = 0; s < count; ++s) {
    const auto data = sectors.subspan(s * 256, 256);
    std::array<std::uint8_t, 8> header{
        0x08, 0, static_cast<std::uint8_t>(s), static_cast<std::uint8_t>(number), id2, id1, 0x0F, 0x0F};
    header[1] = sum_of(std::span(header).subspan(2, 4));
    std::array<std::uint8_t, 260> block{0x07};
    std::ranges::copy(data, block.begin() + 1);
    block[257] = sum_of(data);
    out.insert(out.end(), kSync, 0xFF);
    put_gcr(out, header);
    out.insert(out.end(), kHeaderGap, 0x55);
    out.insert(out.end(), kSync, 0xFF);
    put_gcr(out, block);
    out.insert(out.end(), gap, 0x55);
  }
  out.resize(total, 0x55);
  track.bit_count = static_cast<std::uint32_t>(total * 8);
  track.zone = static_cast<std::uint8_t>(zone_of(physical));
}

// Reads a track's bits round and round, a byte's ten at a time.
class Reader {
public:
  explicit Reader(const GcrDisk::Track& track) : track_(track) {}

  // Goes on past the next sync mark; false if there is none within a turn of `from`.
  bool find_sync(std::uint32_t& at, std::uint32_t end) const {
    int ones = 0;
    for (; at < end + 64; ++at) {
      if (bit(at)) {
        ++ones;
      } else if (ones >= 10) {
        return true;
      } else {
        ones = 0;
      }
    }
    return false;
  }

  bool bytes(std::uint32_t at, std::span<std::uint8_t> out) const {
    bool good = true;
    for (std::size_t i = 0; i < out.size(); i += 4, at += 40) {
      std::array<std::uint8_t, 5> code{};
      for (std::uint32_t b = 0; b < 40; ++b) {
        code[b / 8] = static_cast<std::uint8_t>(code[b / 8] << 1 | (bit(at + b) ? 1 : 0));
      }
      good = gcr_decode5(code.data(), out.data() + i) && good;
    }
    return good;
  }

private:
  [[nodiscard]] bool bit(std::uint32_t at) const { return track_.bit(at % track_.bit_count); }

  const GcrDisk::Track& track_;
};

void read_track(const GcrDisk::Track& track, std::span<std::uint8_t> sectors) {
  if (track.bit_count == 0) {
    return;
  }
  const Reader reader(track);
  int wanted = -1; // the sector whose header went by last
  for (std::uint32_t at = 0; reader.find_sync(at, track.bit_count * 2);) {
    std::array<std::uint8_t, 8> header{};
    std::array<std::uint8_t, 260> block{};
    if (reader.bytes(at, std::span(header).first(4)) && header[0] == 0x08) {
      reader.bytes(at, header);
      wanted = header[1] == sum_of(std::span(header).subspan(2, 4)) ? header[2] : -1;
    } else if (header[0] == 0x07 && wanted >= 0 && static_cast<std::size_t>(wanted) < sectors.size() / 256) {
      reader.bytes(at, block);
      std::ranges::copy(std::span(block).subspan(1, 256), sectors.begin() + wanted * 256);
      wanted = -1;
    }
  }
}

} // namespace

int d80_sectors(int track) {
  constexpr std::array kSectors{23, 25, 27, 29};
  return kSectors[static_cast<std::size_t>(zone_of(track))];
}

bool is_d80(std::span<const std::uint8_t> data) { return data.size() == kSideSize; }
bool is_d82(std::span<const std::uint8_t> data) { return data.size() == 2 * kSideSize; }

GcrDisk load_d80(std::span<const std::uint8_t> data) {
  if (!is_d80(data) && !is_d82(data)) {
    throw GcrFormatError("This is not the size of a D80 or D82 image.");
  }
  GcrDisk disk;
  disk.double_sided = is_d82(data);
  // The identity, in the header block (track 39, sector 0).
  std::size_t header = 0;
  for (int t = 1; t < 39; ++t) {
    header += static_cast<std::size_t>(d80_sectors(t)) * 256;
  }
  const auto id1 = data[header + 0x18], id2 = data[header + 0x19];
  std::size_t at = 0;
  for (int side = 0; side < (disk.double_sided ? 2 : 1); ++side) {
    for (int t = 1; t <= kD80Tracks; ++t) {
      const auto size = static_cast<std::size_t>(d80_sectors(t)) * 256;
      write_track((side == 0 ? disk.tracks : disk.second_side)[static_cast<std::size_t>(t - 1)], data.subspan(at, size),
                  side * kD80Tracks + t, id1, id2);
      at += size;
    }
  }
  disk.pristine = std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.tracks);
  disk.pristine_second_side =
      std::make_shared<const std::array<GcrDisk::Track, GcrDisk::kHalfTracks>>(disk.second_side);
  return disk;
}

std::vector<std::uint8_t> to_d80(const GcrDisk& disk) {
  std::vector<std::uint8_t> out(kSideSize * (disk.double_sided ? 2 : 1));
  std::size_t at = 0;
  for (int side = 0; side < (disk.double_sided ? 2 : 1); ++side) {
    for (int t = 1; t <= kD80Tracks; ++t) {
      const auto size = static_cast<std::size_t>(d80_sectors(t)) * 256;
      read_track((side == 0 ? disk.tracks : disk.second_side)[static_cast<std::size_t>(t - 1)],
                 std::span(out).subspan(at, size));
      at += size;
    }
  }
  return out;
}

} // namespace vitrine::devices
