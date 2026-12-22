// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

// A Commodore GCR disk as the 1541's head sees it: 84 half-tracks (tracks 1-42 and the halves between), each a
// ring of bits as recorded, with the speed zone it was written at (0-3: 250 to 307.7 kbit/s). An empty
// half-track has no bits (the head reads noise there: no sync, no bytes). A double-sided disk (a 1571's) has as
// many again on its second side, which a 1571's second head reads.
//
// The machine's writes change the bits; `dirty` marks a disk written since it was inserted.
class GcrDisk {
public:
  static constexpr int kHalfTracks = 84;

  struct Track {
    std::vector<std::uint8_t> bits;  // packed, first bit in the top bit of bits[0]
    std::uint32_t bit_count = 0;
    std::uint8_t zone = 3;
    [[nodiscard]] bool bit(std::uint32_t i) const { return ((bits[i >> 3] >> (7 - (i & 7))) & 1) != 0; }
    void set_bit(std::uint32_t i, bool v) {
      auto& b = bits[i >> 3];
      const auto m = static_cast<std::uint8_t>(0x80 >> (i & 7));
      b = v ? static_cast<std::uint8_t>(b | m) : static_cast<std::uint8_t>(b & ~m);
    }
  };

  std::array<Track, kHalfTracks> tracks;       // [0] is track 1, [1] track 1.5, ...
  std::array<Track, kHalfTracks> second_side;  // the same, under the second head (a double-sided disk)
  bool double_sided = false;
  bool write_protected = false;
  bool dirty = false;
  // Counts the machine's writes as each one ends (the head's write gate closing) and a state's tracks loaded: what
  // a disk panel's cached report checks. Not state.
  std::uint64_t changes = 0;
  // the tracks as the image had them, for a state saved before any writes
  std::shared_ptr<const std::array<Track, kHalfTracks>> pristine, pristine_second_side;

  // The machine's writes, for savestates: a written disk's tracks in full, or nothing while it is as it came
  // (a state from before the writes brings back the image's tracks).
  void sync_writes(emu::StateArchive& ar);
};

class GcrFormatError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// The speed zone of a whole track (1-42): 3 for 1-17, 2 for 18-24, 1 for 25-30, 0 beyond.
[[nodiscard]] int gcr_zone(int track);
// Sectors on a track (1-42): 21, 19, 18, 17 by zone.
[[nodiscard]] int gcr_sectors(int track);
// A track's length in bytes as the 1541 formats it: 7692, 7142, 6666, 6250 by zone.
[[nodiscard]] int gcr_track_bytes(int track);

// Four bytes as five GCR bytes (each nybble as five bits, no more than two 0s in a row).
void gcr_encode4(const std::uint8_t in[4], std::uint8_t out[5]);
// Five GCR bytes back to four; false if any group is not a GCR code.
bool gcr_decode5(const std::uint8_t in[5], std::uint8_t out[4]);
// A data block's 325 GCR bytes back to its 260 ($07, 256 bytes, the checksum, two off bytes); false if any byte
// up to the checksum is not GCR. The off bytes are not checked: the 1541's DOS ignores them, and many disks
// (mastered or nibbled) have anything there.
bool gcr_decode_block(const std::uint8_t in[325], std::uint8_t out[260]);

// D64: 256-byte sectors, track by track (35 or 40 tracks, 683 or 768 sectors), optionally followed by a
// byte of error code per sector. Laid out as the 1541's FORMAT writes it: each sector a sync, its header
// (with the disk ID from the BAM), a gap, a sync, its data block, and a gap; an error code is reproduced
// (a missing header, a bad checksum, a wrong ID...).
[[nodiscard]] bool is_d64(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_d64(std::span<const std::uint8_t> data);
// G64: the GCR tracks themselves ("GCR-1541", the half-tracks' bytes and speed zones).
[[nodiscard]] bool is_g64(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_g64(std::span<const std::uint8_t> data);
// D71: a 1571's double-sided disk, 1366 sectors (optionally with their error bytes): the first side's 35 tracks
// as a D64's, then the second side's as tracks 36-70 (their headers say so; the speed zones as tracks 1-35).
// load_d64 reads it.
[[nodiscard]] bool is_d71(std::span<const std::uint8_t> data);
// G71: a G64 of both sides ("GCR-1571"): the first side's 84 half-tracks, then the second side's. load_g64 reads it.
[[nodiscard]] bool is_g71(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_gcr_disk(std::span<const std::uint8_t> data);  // any of them, by content and size

// The disk's sectors read back as a D64 (35 tracks, or 40 when any sector beyond 35 can be read; sectors that
// cannot be read are left zero).
[[nodiscard]] std::vector<std::uint8_t> to_d64(const GcrDisk& disk);
// Whether every sector of the disk reads, its checksums right, so that a D64 (or a D71 of a two-sided one) loses none of them. Tracks 36 to 42
// may be unformatted.
[[nodiscard]] bool sectors_all_read(const GcrDisk& disk);
// Both sides read back as a D71 (1366 sectors; a single-sided disk's second side left zero).
[[nodiscard]] std::vector<std::uint8_t> to_d71(const GcrDisk& disk);
// The tracks themselves as a G64 (a double-sided disk as a G71, "GCR-1571"): each half-track's bits and speed zone,
// as the machine left them, so whatever was written (a copy protection's own tracks too) is kept.
[[nodiscard]] std::vector<std::uint8_t> to_g64(const GcrDisk& disk);

} // namespace vitrine::devices
