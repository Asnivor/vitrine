// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::devices {

// A 3.5" disk as Apple's Sony drives write it: two sides of 80 tracks, each a ring of cells of about 2 microseconds, or
// of 1 on a high density disk. The drives turn faster towards the middle, except for MFM. A set cell is a flux reversal somewhere inside it. The cells carry the GCR bytes a
// controller wrote, sync groups, address marks and all, so a copy protection's own tracks fit as well.
//
// Every track always has its cells (an unformatted one has them all clear), so no write allocates.
class SonyDisk {
public:
  static constexpr int kCylinders = 80;
  static constexpr int kSides = 2;
  static constexpr int kTracks = kCylinders * kSides;

  struct Track {
    std::vector<std::uint8_t> bits;  // packed, the first cell in the top bit of bits[0]
    std::uint32_t cell_count = 0;

    [[nodiscard]] bool cell(std::uint32_t index) const { return ((bits[index >> 3] >> (7 - (index & 7))) & 1) != 0; }
    void set_cell(std::uint32_t index, bool on) {
      const auto mask = static_cast<std::uint8_t>(0x80 >> (index & 7));
      auto& byte = bits[index >> 3];
      byte = static_cast<std::uint8_t>(on ? (byte | mask) : (byte & ~mask));
    }
  };
  using Tracks = std::array<Track, kTracks>;

  enum class Kind : std::uint8_t {
    kGcr,        // 400K and 800K
    kMfm,        // 720K
    kHighDensity // 1.44 MB, with the second hole in its case
  };

  SonyDisk() : SonyDisk(Kind::kGcr) {}
  explicit SonyDisk(Kind kind);

  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] bool high_density() const { return kind_ == Kind::kHighDensity; }
  // The cells of an unwritten track.
  [[nodiscard]] std::uint32_t standard_cells(int cylinder) const;

  [[nodiscard]] static int index(int cylinder, int side) { return cylinder * kSides + side; }
  // The speed zone of a cylinder: 0 for cylinders 0-15 up to 4 for 64-79.
  [[nodiscard]] static int zone(int cylinder) { return cylinder / 16; }
  // Sectors on a track: 12, 11, 10, 9, 8 by zone.
  [[nodiscard]] static int sectors(int cylinder) { return 12 - zone(cylinder); }
  // The cells of a track as a Macintosh formats it: a revolution at the zone's speed in cells of 16 clocks of
  // 7.8336 MHz.
  [[nodiscard]] static std::uint32_t nominal_cells(int cylinder);

  [[nodiscard]] const Track& track(int cylinder, int side) const { return tracks_[index(cylinder, side)]; }
  // The image's own track, as a loader builds it. An empty one is given its (clear) cells.
  void set_track(int cylinder, int side, Track track);
  // The loader is done: what is on the disk now is what "unwritten" means.
  void seal();

  // The machine's writes: a cell, and the end of a run of them.
  void write_cell(int cylinder, int side, std::uint32_t cell, bool on);
  void end_write() { ++changes_; }
  [[nodiscard]] bool has_writes() const;
  // Counts the runs of writes and the states loaded, for a disk panel's cached report. Not state.
  [[nodiscard]] std::uint64_t changes() const { return changes_; }

  // The written tracks (a state from before the writes brings the image's own back).
  void sync_writes(emu::StateArchive& archive);

  bool double_sided = false;
  bool write_protected = false;

private:
  Kind kind_;
  Tracks tracks_;
  std::shared_ptr<const Tracks> sealed_;
  std::array<bool, kTracks> written_{};
  std::uint64_t changes_ = 0;
};

} // namespace vitrine::devices
