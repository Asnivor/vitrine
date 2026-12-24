// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A record is eight bytes and then the sector: the cylinder and side it was read from; the cylinder, side, number and
// size code in its ID field; and the length of what follows, low byte first.

#include "devices/storage/floppy/formats/anadisk/anadisk.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <cstddef>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeaderSize = 8;
constexpr int kLastCylinder = 85;
constexpr int kLargestSizeCode = 6;

struct Record {
  int cylinder = 0;
  int side = 0;
  TrackSector sector;
  std::span<const std::uint8_t> data;
};

// The record at `at`, if one can be there.
std::optional<Record> read_record(std::span<const std::uint8_t> image, std::size_t at) {
  if (image.size() - at < kHeaderSize) {
    return std::nullopt;
  }
  const auto header = image.subspan(at, kHeaderSize);
  Record record;
  record.cylinder = header[0];
  record.side = header[1];
  record.sector.c = header[2];
  record.sector.h = header[3];
  record.sector.r = header[4];
  record.sector.n = header[5];
  const std::size_t length = static_cast<std::size_t>(header[6]) | static_cast<std::size_t>(header[7]) << 8;
  const bool sized = record.sector.n <= kLargestSizeCode &&
                     (length == 0 || length == static_cast<std::size_t>(record.sector.size_bytes()));
  if (record.cylinder > kLastCylinder || record.side > 1 || !sized || image.size() - at - kHeaderSize < length) {
    return std::nullopt;
  }
  record.data = image.subspan(at + kHeaderSize, length);
  return record;
}

} // namespace

bool is_anadisk(std::span<const std::uint8_t> image) {
  std::size_t at = 0;
  std::size_t data = 0;
  while (at < image.size()) {
    const auto record = read_record(image, at);
    if (!record) {
      return false;
    }
    data += record->data.size();
    at += kHeaderSize + record->data.size();
  }
  return data > image.size() / 2; // a stretch of zeros reads as records without data
}

FluxDisk flux_from_anadisk(std::span<const std::uint8_t> image) {
  if (!is_anadisk(image)) {
    throw DiskFormatError("not an AnaDisk dump: its sectors don't add up to the file's size");
  }
  std::map<std::pair<int, int>, std::vector<TrackSector>> tracks;
  for (std::size_t at = 0; at < image.size();) {
    auto record = *read_record(image, at);
    at += kHeaderSize + record.data.size();
    record.sector.no_data = record.data.empty();
    record.sector.data.assign(record.data.begin(), record.data.end());
    tracks[{record.cylinder, record.side}].push_back(std::move(record.sector));
  }
  FluxDisk disk;
  for (const auto& [place, sectors] : tracks) {
    disk.set_track(place.first, place.second, build_fitting_track(sectors));
  }
  return disk;
}

} // namespace vitrine::devices
