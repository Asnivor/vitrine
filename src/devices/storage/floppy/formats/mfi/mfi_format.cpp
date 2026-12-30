// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// MAME's floppy images (.mfi): for each track, where on the turn each change of the flux lies, compressed.
// A turn has 200,000,000 parts, which are nanoseconds on a drive of 300 turns a minute. Written from the description of the
// format in MAME's src/lib/formats/mfi_dsk.cpp.

#include "common/compress.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <algorithm>
#include <string_view>

namespace vitrine::devices {

namespace {

constexpr std::string_view kMark("MAMEFLOPPYIMAGE\0", 16);
constexpr std::string_view kOldMark("MESSFLOPPYIMAGE\0", 16);
constexpr std::size_t kHeader = 32;
constexpr std::size_t kEntry = 16;
constexpr int kResolutionShift = 30; // in the count of cylinders: whole, half or quarter tracks
constexpr int kMostCylinders = 84;
constexpr std::uint32_t kLargestTrack = 16u << 20;
constexpr std::int64_t kTurn = 200'000'000;
constexpr int kKindShift = 28;
constexpr std::uint32_t kLengthMask = (1u << kKindShift) - 1;

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
  return d[at] | static_cast<std::uint32_t>(d[at + 1]) << 8 | static_cast<std::uint32_t>(d[at + 2]) << 16 |
         static_cast<std::uint32_t>(d[at + 3]) << 24;
}

bool has_mark(std::span<const std::uint8_t> d, std::string_view mark) {
  return d.size() >= kHeader &&
         std::equal(mark.begin(), mark.end(), d.begin(), [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

struct Changes {
  std::vector<std::int64_t> at; // on the turn
  bool bare = false;            // a stretch without magnetism, which reads as noise
};

// Each word is a kind and how far on from the last one.
Changes changes_of(std::span<const std::uint8_t> words) {
  Changes out;
  std::int64_t time = 0;
  for (std::size_t i = 0; i + 4 <= words.size(); i += 4) {
    const std::uint32_t word = le32(words, i);
    time += word & kLengthMask;
    if (word >> kKindShift == 0) {
      out.at.push_back(time);
    } else {
      out.bare = true;
    }
  }
  return out;
}

// The first version has the stretches between the changes instead: a kind, which is one of the two directions of the flux
// or none, and how long it lasts.
Changes old_changes_of(std::span<const std::uint8_t> words) {
  constexpr std::uint32_t kDirections = 2;
  Changes out;
  const auto kind = [&](std::size_t i) { return le32(words, i) >> kKindShift; };
  if (words.size() < 4) {
    return out;
  }
  std::uint32_t last = kind(words.size() / 4 * 4 - 4); // the turn is closed
  std::int64_t time = 0;
  for (std::size_t i = 0; i + 4 <= words.size(); i += 4) {
    const std::uint32_t now = kind(i);
    if (now < kDirections && last < kDirections && now != last) {
      out.at.push_back(time);
    }
    out.bare = out.bare || now >= kDirections;
    time += le32(words, i) & kLengthMask;
    last = now;
  }
  return out;
}

std::shared_ptr<const MfmTrack> track_of(const Changes& changes) {
  constexpr std::size_t kFewest = 2;
  if (changes.at.size() < kFewest) {
    return nullptr;
  }
  std::vector<std::int64_t> flux;
  flux.reserve(changes.at.size());
  // the first interval began before the end of the turn
  std::int64_t last = changes.at.back() - kTurn;
  for (const std::int64_t at : changes.at) {
    if (at > last) {
      flux.push_back(at - last);
    }
    last = at;
  }
  int cells = 0;
  std::vector<std::uint32_t> timing;
  auto packed = flux_to_cells(flux, nominal_cell_time(flux), cells, &timing);
  auto weak = changes.bare ? weak_runs(packed, cells) : std::vector<std::uint8_t>{};
  return std::make_shared<const MfmTrack>(std::move(packed), cells, std::move(weak), std::move(timing));
}

} // namespace

bool is_mfi(std::span<const std::uint8_t> d) { return has_mark(d, kMark) || has_mark(d, kOldMark); }

FluxDisk flux_from_mfi(std::span<const std::uint8_t> d) {
  if (!is_mfi(d)) {
    throw DiskFormatError("not one of MAME's floppy images");
  }
  const bool old = has_mark(d, kOldMark);
  const std::uint32_t count = le32(d, 16);
  const int resolution = static_cast<int>(count >> kResolutionShift);
  const std::uint32_t cylinders = count & ((1u << kResolutionShift) - 1);
  const std::uint32_t heads = le32(d, 20);
  if (cylinders > kMostCylinders || heads < 1 || heads > 2 || resolution > 2) {
    throw DiskFormatError("the MFI image has an impossible number of tracks");
  }
  FluxDisk disk;
  std::vector<std::uint8_t> words;
  for (std::uint32_t cylinder = 0; cylinder < cylinders; ++cylinder) {
    for (std::uint32_t head = 0; head < heads; ++head) {
      // the tracks between the cylinders are left out
      const std::size_t entry = kHeader + (static_cast<std::size_t>(cylinder << resolution) * heads + head) * kEntry;
      if (entry + kEntry > d.size()) {
        throw DiskFormatError("the MFI image is cut short");
      }
      const std::size_t at = le32(d, entry);
      const std::size_t packed = le32(d, entry + 4);
      const std::uint32_t size = le32(d, entry + 8);
      if (size == 0) {
        continue; // unformatted
      }
      if (at > d.size() || packed > d.size() - at || size > kLargestTrack) {
        throw DiskFormatError("the MFI image is cut short");
      }
      words.resize(size);
      const auto got = zlib_inflate_into(d.subspan(at, packed), words);
      if (!got) {
        throw DiskFormatError("a track of the MFI image is damaged");
      }
      const auto track = std::span(words).first(*got);
      if (auto read = track_of(old ? old_changes_of(track) : changes_of(track))) {
        disk.set_track(static_cast<int>(cylinder), static_cast<int>(head), std::move(read));
      }
    }
  }
  return disk;
}

} // namespace vitrine::devices
