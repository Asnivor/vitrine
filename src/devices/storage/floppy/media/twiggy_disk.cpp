// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/media/twiggy_disk.h"

#include <algorithm>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

// The first track of each speed zone, from the controller's ROM (341-0138).
constexpr int kZones = 8;
constexpr int kZoneStart[kZones] = {0, 4, 11, 17, 23, 29, 35, 42};
constexpr int kMostSectors = 22;

// The ROM measures a revolution where there are 22 sectors, and wants 552,520 of its cycles of half a microsecond.
// The other zones turn faster as they have fewer sectors, so that every sector passes in the same time.
constexpr std::uint32_t kSlowestSpeed = 217'187;
constexpr std::uint64_t kCellsPerSecond = 500'000;
constexpr std::uint64_t kMilliMinute = 60'000;

int zone(int track) {
  int result = 0;
  while (result + 1 < kZones && track >= kZoneStart[result + 1]) {
    ++result;
  }
  return result;
}

} // namespace

int TwiggyDisk::sectors(int track) { return kMostSectors - zone(track); }

std::uint32_t TwiggyDisk::nominal_speed(int track) {
  return kSlowestSpeed * static_cast<std::uint32_t>(kMostSectors) / static_cast<std::uint32_t>(sectors(track));
}

std::uint32_t TwiggyDisk::nominal_cells(int track) {
  return static_cast<std::uint32_t>(kCellsPerSecond * kMilliMinute / nominal_speed(track));
}

TwiggyDisk::TwiggyDisk() {
  for (int place = 0; place < kPlaces; ++place) {
    for (int side = 0; side < kSides; ++side) {
      set_track(place, side, {});
    }
  }
}

void TwiggyDisk::set_track(int place, int side, Track track) {
  if (track.cell_count == 0) {
    track.cell_count = nominal_cells(track_at(place, side));
    track.bits.assign((track.cell_count + 7) / 8, 0);
  }
  tracks_[index(place, side)] = std::move(track);
}

void TwiggyDisk::seal() {
  sealed_ = std::make_shared<const Tracks>(tracks_);
  written_.fill(false);
}

void TwiggyDisk::write_cell(int place, int side, std::uint32_t cell, bool on) {
  const std::size_t number = index(place, side);
  tracks_[number].set_cell(cell, on);
  written_[number] = true;
}

bool TwiggyDisk::has_writes() const { return std::ranges::find(written_, true) != written_.end(); }

void TwiggyDisk::sync_writes(emu::StateArchive& archive) {
  archive.section("TwiggyDisk", 1, [&] {
    for (std::size_t number = 0; number < written_.size(); ++number) {
      const std::string suffix = std::to_string(number);
      bool written = written_[number];
      archive.sync("Written" + suffix, written);
      if (written) {
        archive.sync_vector("Track" + suffix, tracks_[number].bits);
        if (tracks_[number].bits.size() < (tracks_[number].cell_count + 7) / 8) {
          throw emu::StateError("TwiggyDisk: a written track of another length");
        }
      } else if (archive.is_reading() && written_[number] && sealed_) {
        tracks_[number].bits = (*sealed_)[number].bits;
      }
      written_[number] = written;
    }
  });
}

} // namespace vitrine::devices
