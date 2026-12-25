// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/copyqm/copyqm.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeaderSize = 133;
constexpr std::uint8_t kFiller = 0xF6; // for what the file leaves out
constexpr int kLargestSector = 8192;

// Where the header has what is needed; numbers of two bytes have the low one first.
constexpr std::size_t kSectorSize = 0x03;
constexpr std::size_t kSectorsPerTrack = 0x10;
constexpr std::size_t kHeads = 0x12;
constexpr std::size_t kDensity = 0x59; // 0: double, 1: high, 2: extra high
constexpr std::size_t kCylinders = 0x5B;
constexpr std::size_t kCommentLength = 0x6F;
constexpr std::size_t kFirstSector = 0x71; // less one
constexpr std::size_t kInterleave = 0x74;

int word(std::span<const std::uint8_t> image, std::size_t at) { return image[at] | image[at + 1] << 8; }

struct Shape {
  int cylinders = 0;
  int heads = 0;
  int sectors = 0;
  int sector_size = 0;
};

Shape shape_of(std::span<const std::uint8_t> image) {
  return {image[kCylinders], word(image, kHeads), word(image, kSectorsPerTrack), word(image, kSectorSize)};
}

// The sectors: a count and then that many bytes, or a negative count and the one byte to repeat.
std::vector<std::uint8_t> expand(std::span<const std::uint8_t> packed, std::size_t size) {
  std::vector<std::uint8_t> out;
  out.reserve(size);
  std::size_t at = 0;
  while (at + 2 < packed.size() && out.size() < size) {
    const auto count = static_cast<std::int16_t>(word(packed, at));
    at += 2;
    if (count < 0) {
      out.insert(out.end(), static_cast<std::size_t>(-static_cast<int>(count)), packed[at++]);
    } else {
      const auto length = std::min(static_cast<std::size_t>(count), packed.size() - at);
      const auto from = packed.begin() + static_cast<std::ptrdiff_t>(at);
      out.insert(out.end(), from, from + static_cast<std::ptrdiff_t>(length));
      at += length;
    }
  }
  out.resize(size, kFiller);
  return out;
}

// The sectors' order on the track: each is `interleave` places after the one before, or in the next free place.
std::vector<int> order_of(int sectors, int interleave) {
  std::vector<int> order(static_cast<std::size_t>(sectors), -1);
  int place = 0;
  for (int number = 0; number < sectors; ++number) {
    while (order[static_cast<std::size_t>(place)] >= 0) {
      place = (place + 1) % sectors;
    }
    order[static_cast<std::size_t>(place)] = number;
    place = (place + interleave) % sectors;
  }
  return order;
}

} // namespace

bool is_copyqm(std::span<const std::uint8_t> image) {
  if (image.size() <= kHeaderSize || image[0] != 'C' || image[1] != 'Q' || image[2] != 0x14) {
    return false;
  }
  const auto shape = shape_of(image);
  return shape.cylinders > 0 && shape.cylinders <= 85 && (shape.heads == 1 || shape.heads == 2) && shape.sectors > 0 &&
         shape.sectors <= 64 && shape.sector_size >= 128 && shape.sector_size <= kLargestSector &&
         std::has_single_bit(static_cast<unsigned>(shape.sector_size));
}

FluxDisk flux_from_copyqm(std::span<const std::uint8_t> image) {
  if (!is_copyqm(image)) {
    throw DiskFormatError("not a CopyQM file");
  }
  const auto shape = shape_of(image);
  const auto start = kHeaderSize + static_cast<std::size_t>(word(image, kCommentLength));
  if (start >= image.size()) {
    throw DiskFormatError("the CopyQM file ends before its sectors");
  }
  const auto bytes = static_cast<std::size_t>(shape.sector_size);
  const auto count = static_cast<std::size_t>(shape.cylinders) * static_cast<std::size_t>(shape.heads) *
                     static_cast<std::size_t>(shape.sectors);
  const auto data = expand(image.subspan(start), count * bytes);
  const auto order = order_of(shape.sectors, std::max<int>(image[kInterleave], 1));
  const auto size_code = static_cast<std::uint8_t>(std::countr_zero(static_cast<unsigned>(shape.sector_size)) - 7);

  FluxDisk disk;
  std::size_t at = 0;
  for (int cylinder = 0; cylinder < shape.cylinders; ++cylinder) {
    for (int head = 0; head < shape.heads; ++head) {
      std::vector<TrackSector> sectors;
      for (const int number : order) {
        TrackSector sector;
        sector.c = static_cast<std::uint8_t>(cylinder);
        sector.h = static_cast<std::uint8_t>(head);
        sector.r = static_cast<std::uint8_t>(image[kFirstSector] + 1 + number); // FF for sectors from 0
        sector.n = size_code;
        const auto from = data.begin() + static_cast<std::ptrdiff_t>(at + static_cast<std::size_t>(number) * bytes);
        sector.data.assign(from, from + static_cast<std::ptrdiff_t>(bytes));
        sectors.push_back(std::move(sector));
      }
      disk.set_track(cylinder, head, build_fitting_track(sectors, false, image[kDensity] != 0));
      at += static_cast<std::size_t>(shape.sectors) * bytes;
    }
  }
  return disk;
}

} // namespace vitrine::devices
