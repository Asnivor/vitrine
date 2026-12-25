// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout of a sector is what the H-17's ROM writes and reads: fifteen or so zeroes, a sync character with the
// volume, track, sector and check after it, twelve zeroes, another sync character, the data and its check.

#include "devices/storage/floppy/formats/h8d/h8d.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <array>
#include <bit>
#include <optional>

namespace vitrine::devices {
namespace {

constexpr int kSectorBytes = 320; // 128,000 bits a second at 300 turns a minute
constexpr std::uint8_t kSync = 0xFD;
constexpr std::size_t kLead = 15;
constexpr std::size_t kHeaderSize = 4; // volume, track, sector, check
constexpr std::size_t kGap = 12;
constexpr std::size_t kTracks40 = std::size_t{40} * kH8dSectors * kH8dSectorSize;

constexpr std::size_t kLabel = 0x900; // HDOS's label sector

HardSectorDisk::Layout layout_of(std::span<const std::uint8_t> image) {
  constexpr std::size_t kLabelFlags = kLabel + 0x10;
  constexpr int kTwoSides = 0x01;
  constexpr int kEightyTracks = 0x02;
  HardSectorDisk::Layout layout{40, 1, kH8dSectors, kSectorBytes};
  if (image.size() == 4 * kTracks40) {
    layout.cylinders = 80;
    layout.sides = 2;
  } else if (image.size() == 2 * kTracks40) {
    const int flags = is_hdos_disk(image) ? image[kLabelFlags] : kTwoSides;
    if ((flags & kTwoSides) == 0 && (flags & kEightyTracks) != 0) {
      layout.cylinders = 80;
    } else {
      layout.sides = 2;
    }
  }
  return layout;
}

// A sector's bytes from the bit a sync character ends on, or nothing.
std::optional<std::vector<std::uint8_t>> after_sync(std::span<const std::uint8_t> cells, int& position,
                                                    std::size_t size) {
  const int end = static_cast<int>(cells.size()) * 8;
  const auto next = [&] {
    const int bit = (cells[static_cast<std::size_t>(position / 8)] >> (position % 8)) & 1;
    ++position;
    return bit;
  };
  std::uint8_t shift = 0;
  while (position < end && shift != kSync) {
    shift = static_cast<std::uint8_t>((shift >> 1) | (next() << 7));
  }
  if (shift != kSync || position + static_cast<int>(size) * 8 > end) {
    return std::nullopt;
  }
  std::vector<std::uint8_t> bytes(size);
  for (std::uint8_t& byte : bytes) {
    for (int bit = 0; bit < 8; ++bit) {
      byte = static_cast<std::uint8_t>(byte | (next() << bit));
    }
  }
  return bytes;
}

} // namespace

std::uint8_t h17_check(std::span<const std::uint8_t> bytes) {
  std::uint8_t check = 0;
  for (const std::uint8_t byte : bytes) {
    check = std::rotl(static_cast<std::uint8_t>(check ^ byte), 1);
  }
  return check;
}

bool is_h8d_size(std::size_t size) { return size == kTracks40 || size == 2 * kTracks40 || size == 4 * kTracks40; }

// HDOS's boot code, version 1 and then 2 and 3.
bool is_hdos_disk(std::span<const std::uint8_t> image) {
  constexpr std::array<std::uint8_t, 4> kFirst = {0xAF, 0xD3, 0x7D, 0xCD};
  constexpr std::array<std::uint8_t, 3> kLater = {0xC3, 0xA0, 0x22};
  return image.size() >= kLabel + kH8dSectorSize && (std::ranges::equal(image.first(kFirst.size()), kFirst) ||
                                                     std::ranges::equal(image.first(kLater.size()), kLater));
}

HardSectorDisk read_h8d(std::span<const std::uint8_t> image) {
  if (!is_h8d_size(image.size())) {
    throw DiskFormatError("Not an H8D disk: it isn't 40 or 80 tracks of ten sectors");
  }
  const HardSectorDisk::Layout layout = layout_of(image);
  HardSectorDisk disk(layout);
  // HDOS numbers its disks, in the label and in the header of every sector but the first track's.
  const std::uint8_t volume = is_hdos_disk(image) ? image[kLabel] : std::uint8_t{0};
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < layout.cylinders; ++cylinder) {
    for (int side = 0; side < layout.sides; ++side) {
      const int track = cylinder * layout.sides + side;
      for (int number = 0; number < kH8dSectors; ++number) {
        const std::span<std::uint8_t> cells = disk.sector_to_fill(cylinder, side, number);
        std::array<std::uint8_t, kHeaderSize> header = {track == 0 ? std::uint8_t{0} : volume,
                                                        static_cast<std::uint8_t>(track),
                                                        static_cast<std::uint8_t>(number), 0};
        header[3] = h17_check(std::span(header).first(3));
        const auto data = image.subspan(at, kH8dSectorSize);
        at += kH8dSectorSize;
        cells[kLead] = kSync;
        std::ranges::copy(header, cells.begin() + kLead + 1);
        constexpr std::size_t kData = kLead + 1 + kHeaderSize + kGap;
        cells[kData] = kSync;
        std::ranges::copy(data, cells.begin() + kData + 1);
        cells[kData + 1 + kH8dSectorSize] = h17_check(data);
      }
    }
  }
  disk.finish_loading();
  return disk;
}

std::vector<std::uint8_t> write_h8d(const HardSectorDisk& disk) {
  const HardSectorDisk::Layout& layout = disk.layout();
  std::vector<std::uint8_t> image;
  for (int cylinder = 0; cylinder < layout.cylinders; ++cylinder) {
    for (int side = 0; side < layout.sides; ++side) {
      const std::size_t base = image.size();
      image.resize(base + kH8dSectors * kH8dSectorSize, 0);
      for (int number = 0; number < layout.sectors; ++number) {
        const auto cells = disk.sector(cylinder, side, number);
        int position = 0;
        const auto header = after_sync(cells, position, kHeaderSize);
        if (!header || h17_check(std::span(*header).first(3)) != header->back() || (*header)[2] >= kH8dSectors) {
          continue;
        }
        const auto data = after_sync(cells, position, kH8dSectorSize);
        if (data) {
          std::ranges::copy(*data, image.begin() + static_cast<std::ptrdiff_t>(base + (*header)[2] * kH8dSectorSize));
        }
      }
    }
  }
  return image;
}

} // namespace vitrine::devices
