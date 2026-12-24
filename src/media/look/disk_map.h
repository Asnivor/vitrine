// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The tracks of a disk and the sectors on each: as they were recorded, where the image says; else as the disk's machine
// would have them.
namespace vitrine::media {

struct MapSector {
  int track = 0, head = 0, number = 0; // what its own ID says
  int size_code = -1;                  // the ID's; -1: this kind of disk has none
  int bytes = 0;                       // of data
  bool deleted = false;                // its data are marked deleted
  bool weak = false;                   // they read differently each time
  bool id_ok = true, data_ok = true;   // the checks at the end of each
  bool has_data = true;                // else there is an ID and nothing after it
  double start = 0, length = 0;    // on the track, whose whole length is 1; it may go past the end, to the start again
  int gap = -1;                    // bytes from its end to the next one's ID; -1: not known
  std::optional<std::uint64_t> at; // where its data are among the disk's sectors, if they are there

  [[nodiscard]] bool good() const { return id_ok && data_ok && has_data && !weak; }
};

struct MapTrack {
  int cylinder = 0, side = 0;
  double number = 0;    // as the machine counts them: a Commodore's from 1, with halves
  std::string encoding; // "MFM", "FM", "GCR"; empty: nothing is recorded there
  int bytes = 0;        // its length, if known
  bool unusual = false; // its sectors aren't as most tracks have them
  std::vector<MapSector> sectors;
  // Round the track in equal steps: how thick the recorded bits are, 0 to 255. Empty if the image hasn't got them.
  std::vector<std::uint8_t> surface;
};

struct DiskMap {
  bool recorded = false; // the places and checks are the image's own, not only how such a disk would be written
  int cylinders = 0, sides = 0;
  std::vector<MapTrack> tracks; // by cylinder, then side
  int sectors = 0, bad = 0, weak = 0, deleted = 0, missing = 0;
  std::string about; // "80 tracks, 2 sides, 9 sectors of 512 bytes"
};

// Throws std::runtime_error, with a reason for the user, for what has no tracks: a tape, a hard disk, a CD.
[[nodiscard]] DiskMap disk_map(const Medium& medium);

} // namespace vitrine::media
