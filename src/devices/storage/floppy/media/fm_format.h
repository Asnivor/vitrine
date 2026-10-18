// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// FM (single density) on the same tracks of cells as MFM. A track's cells are 2 us apart (MFM's double
// density at 250 kbit/s); FM runs at half the rate, so each of its bits takes four cells: the clock
// pulse, a gap, the data pulse, a gap. A byte is 32 cells and a track at 300 rpm holds 3125 of them.
// Address marks are bytes with clock bits missing: &FE (ID), &FB (data), &F8-&FA (deleted data) with
// the clock &C7, and &FC (index) with &D7. The CRC (CCITT, preset &FFFF) runs from the mark byte.
// The BBC Micro's DFS discs (the 8271's, and the 1770's in FM) are FM; a mixed track is no trouble.
class FmTrackWriter {
public:
  static constexpr int kCellsPerByte = 32;
  static constexpr std::uint8_t kMarkClock = 0xC7;   // ID and data marks
  static constexpr std::uint8_t kIndexClock = 0xD7;  // the index mark

  void write_byte(std::uint8_t data, std::uint8_t clock = 0xFF);
  void write_bytes(std::uint8_t value, int count);
  void write_bytes(std::span<const std::uint8_t> data);
  // A run of bytes read differently each time (weak), with the standard clock.
  void write_byte_weak(std::uint8_t data);
  // The rest of the track, filled with the gap byte to `cells`.
  void pad_to(int cells, std::uint8_t gap = 0xFF);
  [[nodiscard]] int cell_count() const { return static_cast<int>(cells_.size()); }
  [[nodiscard]] std::shared_ptr<const MfmTrack> build() const;

private:
  std::vector<std::uint8_t> cells_;
  std::vector<std::uint8_t> weak_;
};

// Reads FM bytes and marks back off a track.
class FmTrackReader {
public:
  FmTrackReader(const MfmTrack& track, WeakBitRng& rng) : t_(track), rng_(rng) {}
  [[nodiscard]] int cell_count() const { return t_.cell_count(); }
  // The next address mark at or after `pos`: its data byte and clock; `pos` is left after it and
  // `mark_start` where it began.
  bool find_address_mark(int& pos, std::uint8_t& mark, std::uint8_t& clock, int& mark_start);
  std::uint8_t read_byte(int& pos);
  std::vector<std::uint8_t> read_bytes(int& pos, int count);
  // The data and clock bits of the byte at `pos`.
  [[nodiscard]] std::uint8_t data_at(int pos);
  [[nodiscard]] std::uint8_t clock_at(int pos) const;

private:
  const MfmTrack& t_;
  WeakBitRng& rng_;
};

namespace fm_format {

// The CRC of a field from its mark byte.
[[nodiscard]] std::uint16_t crc(std::uint8_t mark, const std::uint8_t* bytes, std::size_t count);

// The IBM 3740 layout: per sector 6 bytes of &00, the ID, 11 bytes of &FF, 6 of &00, the data field,
// then gap 3; the track filled with &FF to its 3125 bytes.
[[nodiscard]] std::shared_ptr<const MfmTrack> build_standard_track(const std::vector<TrackSector>& sectors,
                                                                   int gap3 = 21, int gap1 = 16);
[[nodiscard]] std::vector<SectorLocation> decode_sector_locations(const MfmTrack& track, WeakBitRng& rng);
[[nodiscard]] std::vector<DecodedSector> decode_sectors(const MfmTrack& track, WeakBitRng& rng);

} // namespace fm_format

} // namespace vitrine::devices
