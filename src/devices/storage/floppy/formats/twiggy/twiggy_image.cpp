// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/twiggy/twiggy_image.h"

#include "devices/storage/floppy/formats/mac/mac_disk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::size_t kSectors = 1702;
constexpr std::size_t kDataBytes = kSectors * kMacDataBytes;
constexpr std::size_t kTagBytes = kSectors * kMacTagBytes;

// DiskCopy 4.2's header.
constexpr std::size_t kHeader = 0x54;
constexpr std::size_t kDataSize = 0x40;
constexpr std::size_t kTagSize = 0x44;
constexpr std::size_t kEncoding = 0x50;
constexpr std::size_t kMagic = 0x52;

// A track as the controller's own program formats it.
constexpr std::uint8_t kSyncByte = 0xff;
constexpr std::uint8_t kMarkByte = 0xa9;    // a run of these before the first sector tells the program the speed
constexpr int kMarkBytes = 10;
constexpr int kGapBytes = 27;               // of sync, before a header
constexpr int kDataGapBytes = 5;            // and between it and its data
// The clear cells after a byte of sync, which let the controller find its place.
constexpr unsigned kSyncZeros = 2;
constexpr unsigned kFormat = 1;
constexpr unsigned kSpeedTrackNumber = 0x3f;
constexpr std::array<std::uint8_t, 3> kHeaderMark = {0xd5, 0xaa, 0x96};
constexpr std::array<std::uint8_t, 3> kHeaderEnd = {0xde, 0xaa, 0xeb};
constexpr std::array<std::uint8_t, 3> kDataMark = {0xd5, 0xaa, 0xad};
constexpr std::array<std::uint8_t, 3> kDataEnd = {0xde, 0xaa, 0xff};

std::uint32_t get_be32(std::span<const std::uint8_t> data, std::size_t at) {
  return (static_cast<std::uint32_t>(data[at]) << 24) | (static_cast<std::uint32_t>(data[at + 1]) << 16) |
         (static_cast<std::uint32_t>(data[at + 2]) << 8) | data[at + 3];
}

class CellWriter {
public:
  void cell(bool on) {
    if ((track_.cell_count & 7) == 0) {
      track_.bits.push_back(0);
    }
    ++track_.cell_count;
    track_.set_cell(track_.cell_count - 1, on);
  }
  void bytes(std::span<const std::uint8_t> values) {
    for (const std::uint8_t value : values) {
      for (int bit = 7; bit >= 0; --bit) {
        cell(((value >> bit) & 1) != 0);
      }
    }
  }
  void sync(int count) {
    for (int i = 0; i < count; ++i) {
      bytes(std::span(&kSyncByte, 1));
      for (unsigned zero = 0; zero < kSyncZeros; ++zero) {
        cell(false);
      }
    }
  }
  [[nodiscard]] std::uint32_t cells() const { return track_.cell_count; }
  [[nodiscard]] TwiggyDisk::Track take() { return std::move(track_); }

private:
  TwiggyDisk::Track track_;
};

// The sectors go round in two halves: 0, 11, 1, 12...
std::vector<unsigned> sector_order(unsigned count) {
  std::vector<unsigned> order;
  const unsigned half = (count + 1) / 2;
  for (unsigned i = 0; i < half; ++i) {
    order.push_back(i);
    if (half + i < count) {
      order.push_back(half + i);
    }
  }
  return order;
}

// `sectors`: tags and data of each, by number.
TwiggyDisk::Track build_track(int track, int side, unsigned number, std::span<const MacSector> sectors) {
  CellWriter out;
  constexpr std::uint32_t kSyncCells = 8 + kSyncZeros;
  bool first = true;
  for (const unsigned sector : sector_order(static_cast<unsigned>(sectors.size()))) {
    out.sync(kGapBytes);
    if (first) {
      const std::array<std::uint8_t, kMarkBytes> mark = [] {
        std::array<std::uint8_t, kMarkBytes> bytes{};
        bytes.fill(kMarkByte);
        return bytes;
      }();
      out.bytes(mark);
      first = false;
    }
    out.bytes(kHeaderMark);
    out.bytes(encode_mac_header(number, sector, static_cast<unsigned>(side), kFormat));
    out.bytes(kHeaderEnd);
    out.sync(kDataGapBytes);
    out.bytes(kDataMark);
    out.bytes(encode_mac_data(sector, sectors[sector]));
    out.bytes(kDataEnd);
  }
  // what is left of the revolution is sync
  const std::uint32_t total = TwiggyDisk::nominal_cells(track);
  while (out.cells() + kSyncCells <= total) {
    out.sync(1);
  }
  while (out.cells() < total) {
    out.cell(true);
  }
  return out.take();
}

} // namespace

bool is_twiggy_image(std::span<const std::uint8_t> start, std::uint64_t size) {
  constexpr std::uint8_t kLongestName = 63;
  return start.size() >= kHeader && size >= kHeader + kDataBytes && start[0] <= kLongestName && start[kMagic] == 1 &&
         start[kMagic + 1] == 0 && get_be32(start, kDataSize) == kDataBytes;
}

TwiggyImage load_twiggy_image(std::span<const std::uint8_t> image) {
  if (!is_twiggy_image(image, image.size())) {
    throw TwiggyImageError("The Lisa 1's drives take DiskCopy 4.2 images of its own 860K disks");
  }
  const std::size_t tag_bytes = std::min<std::size_t>(get_be32(image, kTagSize), image.size() - kHeader - kDataBytes);
  if (tag_bytes < kTagBytes) {
    throw TwiggyImageError("The image has no tags, which a Lisa's disk needs");
  }
  TwiggyImage result;
  result.header.assign(image.begin(), image.begin() + static_cast<std::ptrdiff_t>(kHeader));
  std::size_t block = 0;
  std::vector<MacSector> sectors;
  for (int side = 0; side < TwiggyDisk::kSides; ++side) {
    for (int track = 0; track < TwiggyDisk::kDataTracks; ++track) {
      sectors.assign(static_cast<std::size_t>(TwiggyDisk::sectors(track)), MacSector{});
      for (MacSector& sector : sectors) {
        const auto tags = image.subspan(kHeader + kDataBytes + block * kMacTagBytes, kMacTagBytes);
        const auto data = image.subspan(kHeader + block * kMacDataBytes, kMacDataBytes);
        std::ranges::copy(data, std::ranges::copy(tags, sector.begin()).out);
        ++block;
      }
      result.disk.set_track(TwiggyDisk::place_of(track, side), side,
                            build_track(track, side, static_cast<unsigned>(track), sectors));
    }
    // the track for the speed, whose sectors are empty
    const int spare = TwiggyDisk::track_at(0, side);
    sectors.assign(static_cast<std::size_t>(TwiggyDisk::sectors(spare)), MacSector{});
    result.disk.set_track(0, side, build_track(spare, side, kSpeedTrackNumber, sectors));
  }
  result.disk.seal();
  return result;
}

std::vector<std::uint8_t> write_twiggy_image(const TwiggyImage& source) {
  std::vector<std::uint8_t> data;
  std::vector<std::uint8_t> tags;
  data.reserve(kDataBytes);
  tags.reserve(kTagBytes);
  for (int side = 0; side < TwiggyDisk::kSides; ++side) {
    for (int track = 0; track < TwiggyDisk::kDataTracks; ++track) {
      const auto& cells = source.disk.track(TwiggyDisk::place_of(track, side), side);
      for (const auto& read : read_mac_sectors(cells, static_cast<std::size_t>(TwiggyDisk::sectors(track)))) {
        const MacSector sector = read.value_or(MacSector{});
        tags.insert(tags.end(), sector.begin(), sector.begin() + kMacTagBytes);
        data.insert(data.end(), sector.begin() + kMacTagBytes, sector.end());
      }
    }
  }
  return write_disk_copy(source.header, data, tags, source.header[kEncoding]);
}

} // namespace vitrine::devices
