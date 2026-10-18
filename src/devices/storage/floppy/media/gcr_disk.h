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
// half-track has no bits (the head reads noise there: no sync, no bytes).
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

  std::array<Track, kHalfTracks> tracks;  // [0] is track 1, [1] track 1.5, ...
  bool write_protected = false;
  bool dirty = false;
  // the tracks as the image had them, for a state saved before any writes
  std::shared_ptr<const std::array<Track, kHalfTracks>> pristine;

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

// D64: 256-byte sectors, track by track (35 or 40 tracks, 683 or 768 sectors), optionally followed by a
// byte of error code per sector. Laid out as the 1541's FORMAT writes it: each sector a sync, its header
// (with the disk ID from the BAM), a gap, a sync, its data block, and a gap; an error code is reproduced
// (a missing header, a bad checksum, a wrong ID...).
[[nodiscard]] bool is_d64(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_d64(std::span<const std::uint8_t> data);
// G64: the GCR tracks themselves ("GCR-1541", the half-tracks' bytes and speed zones).
[[nodiscard]] bool is_g64(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_g64(std::span<const std::uint8_t> data);
[[nodiscard]] GcrDisk load_gcr_disk(std::span<const std::uint8_t> data);  // either, by content and size

// The disk's sectors read back as a D64 (35 tracks, or 40 when any sector beyond 35 can be read; sectors that
// cannot be read are left zero).
[[nodiscard]] std::vector<std::uint8_t> to_d64(const GcrDisk& disk);

} // namespace vitrine::devices
