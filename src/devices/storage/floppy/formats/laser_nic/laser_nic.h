// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace vitrine::devices {

[[nodiscard]] bool is_laser_nic(std::span<const std::uint8_t> image);

// A disk as the cells of its tracks (README.md).
class NibbleDisk {
public:
  static constexpr std::size_t kCells = 50'000; // a turn at 4 us a cell
  static constexpr std::size_t kImageTrack = 8192;
  static constexpr std::size_t kSideTracks = 40;

  // Throws std::runtime_error for anything that isn't such an image.
  static NibbleDisk from_nic(std::span<const std::uint8_t> image);
  [[nodiscard]] std::vector<std::uint8_t> to_nic() const;

  [[nodiscard]] int sides() const { return tracks_.size() >= 2 * kSideTracks ? 2 : 1; }
  // The place of a track in the disk, the last one where the head is beyond them.
  [[nodiscard]] std::size_t track_at(int cylinder, int side) const;
  [[nodiscard]] bool cell(std::size_t track, std::size_t at) const { return tracks_[track][at] != 0; }
  // Keeps the track as it was, once, so that a savestate can undo the writing.
  void begin_write(std::size_t track);
  void set_cell(std::size_t track, std::size_t at, bool value) {
    tracks_[track][at] = static_cast<std::uint8_t>(value ? 1 : 0);
  }
  [[nodiscard]] bool has_writes() const { return !originals_.empty(); }

  void sync_writes(emu::StateArchive& archive);

  bool write_protected = false;

private:
  using Cells = std::vector<std::uint8_t>; // one a cell

  std::vector<Cells> tracks_;
  std::map<std::size_t, Cells> originals_;
};

} // namespace vitrine::devices
