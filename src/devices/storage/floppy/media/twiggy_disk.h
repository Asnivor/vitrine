// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/sony_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vitrine::devices {

// A disk for the first Lisa's "Twiggy" drive (Apple's FileWare): 5.25" with two windows, recorded at a variable speed.
// The heads are on opposite sides of the spindle, so side 1's tracks count outwards where side 0's count inwards: a
// place of the carriage has a track of each. A track is a ring of cells of about 2 microseconds, as on a SonyDisk.
class TwiggyDisk {
public:
  using Track = SonyDisk::Track;

  static constexpr int kSides = 2;
  static constexpr int kDataTracks = 46;
  // Beyond the last track of side 0 and before the first of side 1: the track that the drive's speed is measured on.
  static constexpr int kPlaces = kDataTracks + 1;
  static constexpr int kTracks = kPlaces * kSides;

  TwiggyDisk();

  // The track that a side has at a place of the carriage. -1 and 46 are the two for the speed.
  [[nodiscard]] static constexpr int track_at(int place, int side) {
    return side != 0 ? place - 1 : kDataTracks - place;
  }
  [[nodiscard]] static constexpr int place_of(int track, int side) {
    return side != 0 ? track + 1 : kDataTracks - track;
  }
  // Sectors on a track: 22 at the outside down to 15.
  [[nodiscard]] static int sectors(int track);
  // The speed that the computer sets for a track, in thousandths of a revolution a minute, and the cells that a
  // revolution then has.
  [[nodiscard]] static std::uint32_t nominal_speed(int track);
  [[nodiscard]] static std::uint32_t nominal_cells(int track);

  [[nodiscard]] const Track& track(int place, int side) const { return tracks_[index(place, side)]; }
  // The image's own track, as a loader builds it. An empty one is given its (clear) cells.
  void set_track(int place, int side, Track track);
  // The loader is done: what is on the disk now is what "unwritten" means.
  void seal();

  // The machine's writes: a cell, and the end of a run of them.
  void write_cell(int place, int side, std::uint32_t cell, bool on);
  [[nodiscard]] bool has_writes() const;

  // The written tracks (a state from before the writes brings the image's own back).
  void sync_writes(emu::StateArchive& archive);

  bool write_protected = false;

private:
  using Tracks = std::array<Track, kTracks>;

  [[nodiscard]] static constexpr std::size_t index(int place, int side) {
    return static_cast<std::size_t>(place) * kSides + static_cast<std::size_t>(side);
  }

  Tracks tracks_;
  std::shared_ptr<const Tracks> sealed_;
  std::array<bool, kTracks> written_{};
};

} // namespace vitrine::devices
