// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/sony_disk.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {
namespace {
// Revolutions a minute by zone (Inside Macintosh volume III, "The Disk Driver"; Guide to the Macintosh Family
// Hardware, chapter 9).
constexpr std::uint32_t kZoneSpeed[] = {394, 429, 472, 525, 590};
constexpr std::uint32_t kClock = 7833600;
constexpr std::uint32_t kClocksPerCell = 16;
constexpr std::uint32_t kSecondsPerMinute = 60;
} // namespace

std::uint32_t SonyDisk::nominal_cells(int cylinder) {
  return kSecondsPerMinute * (kClock / kClocksPerCell) / kZoneSpeed[zone(cylinder)];
}

std::uint32_t SonyDisk::standard_cells(int cylinder) const {
  constexpr std::uint32_t kMfmCells = 100000; // a revolution of 200 ms at 300 a minute, 2 us each
  constexpr std::uint32_t kHighDensityCells = 200000;
  return kind_ == Kind::kGcr ? nominal_cells(cylinder) : kind_ == Kind::kMfm ? kMfmCells : kHighDensityCells;
}

SonyDisk::SonyDisk(Kind kind) : kind_(kind) {
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < kSides; ++side) {
      set_track(cylinder, side, {});
    }
  }
}

void SonyDisk::set_track(int cylinder, int side, Track track) {
  if (track.cell_count == 0) {
    track.cell_count = standard_cells(cylinder);
    track.bits.assign((track.cell_count + 7) / 8, 0);
  }
  tracks_[index(cylinder, side)] = std::move(track);
}

void SonyDisk::seal() {
  sealed_ = std::make_shared<const Tracks>(tracks_);
  written_.fill(false);
}

void SonyDisk::write_cell(int cylinder, int side, std::uint32_t cell, bool on) {
  const int number = index(cylinder, side);
  tracks_[number].set_cell(cell, on);
  written_[number] = true;
}

bool SonyDisk::has_writes() const {
  return std::ranges::find(written_, true) != written_.end();
}

void SonyDisk::sync_writes(emu::StateArchive& archive) {
  archive.section("SonyDisk", 1, [&] {
    for (int number = 0; number < kTracks; ++number) {
      const std::string suffix = std::to_string(number);
      bool written = written_[number];
      archive.sync("Written" + suffix, written);
      if (written) {
        archive.sync_vector("Track" + suffix, tracks_[number].bits);
        if (tracks_[number].bits.size() < (tracks_[number].cell_count + 7) / 8) {
          throw emu::StateError("SonyDisk: a written track of another length");
        }
      } else if (archive.is_reading() && written_[number] && sealed_) {
        tracks_[number].bits = (*sealed_)[number].bits;
      }
      written_[number] = written;
    }
  });
  if (archive.is_reading()) {
    ++changes_;
  }
}

} // namespace vitrine::devices
