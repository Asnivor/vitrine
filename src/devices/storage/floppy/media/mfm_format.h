// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// A sector to lay down on a track.
struct TrackSector {
  std::uint8_t c = 0, h = 0, r = 0, n = 0;
  std::vector<std::uint8_t> data;
  bool deleted = false;          // a Deleted DAM (&F8) instead of &FB
  std::uint8_t fm_mark = 0;      // single density: this data mark (&F9 or &FA), whatever `deleted` says
  bool id_crc_error = false;     // corrupt the ID field's CRC
  bool data_crc_error = false;   // corrupt the data field's CRC
  // Several recorded reads of a weak sector: where they disagree the bytes are written weak.
  std::vector<std::vector<std::uint8_t>> weak_copies = {};
  int data_size_override = 0;    // a data field of this size rather than N's
  bool no_data = false;          // an ID with no data field after it (the FDC finds no data mark)
  [[nodiscard]] int size_bytes() const { return 128 << (n & 7); }
};

// A sector as read back off a track.
struct DecodedSector {
  std::uint8_t c = 0, h = 0, r = 0, n = 0;
  std::vector<std::uint8_t> data;
  bool has_data = false;
  bool id_crc_ok = false;
  bool data_crc_ok = false;
  bool deleted = false;
  [[nodiscard]] int size_bytes() const { return 128 << (n & 7); }
};

struct SectorLocation {
  DecodedSector sector;
  int data_start_cell = 0;  // where its first data byte starts on the track
};

// The IBM System-34 MFM track layout: building standard tracks and decoding any track's sectors.
namespace mfm_format {

// `index_gap`: no index mark, and this many bytes before the first sector.
[[nodiscard]] std::shared_ptr<const MfmTrack> build_standard_track(const std::vector<TrackSector>& sectors, int gap3 = 78,
                                                                   int index_gap = 0);
// Every sector on the track once, in the order they pass the head from cell 0.
// `nested` also finds the sectors whose marks lie inside another sector's data field, as a controller searching for one
// does (Broderbund's protected PC disks).
[[nodiscard]] std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track, WeakBitRng& rng,
                                                                  bool nested = false);
[[nodiscard]] std::vector<DecodedSector> decode_sectors(const MfmTrack& track, WeakBitRng& rng);
[[nodiscard]] std::vector<TrackSector> to_track_sectors(const MfmTrack& track, WeakBitRng& rng);
// An ID field that no data field follows, and how many of the track's sectors with data come before it.
struct LoneId {
  DecodedSector sector; // without data
  std::size_t before = 0;
};
[[nodiscard]] std::vector<LoneId> lone_ids(const MfmTrack& track, WeakBitRng& rng);
[[nodiscard]] std::uint16_t id_field_crc(std::uint8_t c, std::uint8_t h, std::uint8_t r, std::uint8_t n);

// The whole track as a controller's Read Track gives it, from the index: gaps, marks, CRCs and all. Every A1 and C2
// sync moves the bytes' boundary to it. `ends` is the cell at which each byte is complete.
struct TrackBytes {
  std::vector<std::uint8_t> bytes;
  std::vector<int> ends;
};
// `wd2797`: an A1 and the 4E after it have a C2's cells across them, which that chip can't take for one: the NABU's
// CP/M reads the bytes after two A1s.
[[nodiscard]] TrackBytes track_bytes(const MfmTrack& track, WeakBitRng& rng, bool wd2797 = false);

} // namespace mfm_format

} // namespace vitrine::devices
