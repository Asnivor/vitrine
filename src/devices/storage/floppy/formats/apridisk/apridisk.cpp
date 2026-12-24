// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apridisk/apridisk.h"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

using namespace std::string_view_literals;

constexpr std::size_t kFileHeader = 128;
constexpr std::string_view kSignature = "ACT Apricot disk image\x1A\x04"sv;
constexpr std::size_t kSectorBytes = 512;

// An item's header: its kind, how it is stored, the header's own length, the data's, and a sector's place.
constexpr std::size_t kItemHeader = 16;
constexpr std::uint32_t kSectorItem = 0xE31D0001;
constexpr std::uint32_t kCommentItem = 0xE31D0002;
constexpr std::uint32_t kStored = 0x9E90;
constexpr std::uint32_t kRepeated = 0x3E5A; // a count and a byte

constexpr int kMostCylinders = 84;
constexpr int kMostSectors = 36;

std::uint32_t number(std::span<const std::uint8_t> data, std::size_t at, std::size_t bytes) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < bytes; ++index) {
    value |= static_cast<std::uint32_t>(data[at + index]) << (8 * index);
  }
  return value;
}

struct Sector {
  int cylinder = 0;
  int head = 0;
  int number = 0;
  std::vector<std::uint8_t> data;
};

} // namespace

bool is_apridisk(std::span<const std::uint8_t> image) {
  return image.size() >= kFileHeader &&
         std::equal(kSignature.begin(), kSignature.end(), image.begin(),
                    [](char expected, std::uint8_t found) { return static_cast<std::uint8_t>(expected) == found; });
}

ApridiskImage parse_apridisk(std::span<const std::uint8_t> image) {
  if (!is_apridisk(image)) {
    throw DiskFormatError("This isn't an Apridisk image.");
  }
  ApridiskImage result;
  std::vector<Sector> sectors;
  int cylinders = 0;
  int heads = 1;
  int per_track = 0;
  for (std::size_t at = kFileHeader; at + kItemHeader <= image.size();) {
    const std::uint32_t kind = number(image, at, 4);
    const std::uint32_t storage = number(image, at + 4, 2);
    const std::size_t header = number(image, at + 6, 2);
    const std::size_t length = number(image, at + 8, 4);
    if (header < kItemHeader || header > image.size() - at || length > image.size() - at - header) {
      throw DiskFormatError("The Apridisk image is cut short.");
    }
    const std::span<const std::uint8_t> data = image.subspan(at + header, length);
    if (kind == kSectorItem) {
      Sector sector{static_cast<int>(number(image, at + 14, 2)), image[at + 12], image[at + 13], {}};
      if (storage == kStored) {
        sector.data.assign(data.begin(), data.end());
      } else if (storage == kRepeated && length >= 3) {
        sector.data.assign(number(data, 0, 2), data[2]);
      }
      if (sector.data.size() != kSectorBytes || sector.cylinder >= kMostCylinders || sector.head > 1 ||
          sector.number < 1 || sector.number > kMostSectors) {
        throw DiskFormatError("The Apridisk image has a sector that no Apricot disk has.");
      }
      cylinders = std::max(cylinders, sector.cylinder + 1);
      heads = std::max(heads, sector.head + 1);
      per_track = std::max(per_track, sector.number);
      sectors.push_back(std::move(sector));
    } else if (kind == kCommentItem) {
      result.comment.assign(data.begin(), data.end());
      while (!result.comment.empty() && result.comment.back() == '\0') {
        result.comment.pop_back();
      }
    }
    at += header + length;
  }
  if (sectors.empty()) {
    throw DiskFormatError("The Apridisk image has no sectors.");
  }
  // The two disks that the Apricots have: 70 tracks on one side and 80 on both.
  constexpr int kGap = 80;
  result.geometry = {std::max(cylinders, heads == 1 ? 70 : 80), heads, std::max(per_track, 9),
                     static_cast<int>(kSectorBytes), 1, per_track > 9 ? 12 : kGap};
  result.sectors.assign(static_cast<std::size_t>(result.geometry.cylinders) * static_cast<std::size_t>(heads) *
                            static_cast<std::size_t>(result.geometry.sectors_per_track) * kSectorBytes,
                        0);
  for (const Sector& sector : sectors) {
    const int index =
        (sector.cylinder * heads + sector.head) * result.geometry.sectors_per_track + sector.number - 1;
    const auto start = static_cast<std::size_t>(index) * kSectorBytes;
    std::ranges::copy(sector.data, result.sectors.begin() + static_cast<std::ptrdiff_t>(start));
  }
  return result;
}

} // namespace vitrine::devices
