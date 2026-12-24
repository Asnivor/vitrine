// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A hard-sectored disk, whose sectors begin at holes punched in it. Its controllers have no formatting to look for and
// no clock to find in the signal: each reads the bits that pass at its own rate from the hole on. So a track is kept as
// its data bits, sector after sector, the lowest bit of a byte first.
class HardSectorDisk {
public:
  struct Layout {
    int cylinders = 0;
    int sides = 1;
    int sectors = 0;      // holes in a turn, without the index hole
    int sector_bytes = 0; // that pass between two holes
  };

  explicit HardSectorDisk(const Layout& layout);
  // One whose image is its sectors' bytes in order. A longer image has something else at its end.
  HardSectorDisk(const Layout& layout, std::span<const std::uint8_t> image);

  [[nodiscard]] const Layout& layout() const { return layout_; }
  [[nodiscard]] int track_bits() const { return layout_.sectors * layout_.sector_bytes * 8; }
  [[nodiscard]] bool has_track(int cylinder, int side) const {
    return cylinder >= 0 && cylinder < layout_.cylinders && side >= 0 && side < layout_.sides;
  }

  // Bits past the last track read as nothing.
  [[nodiscard]] bool bit(int cylinder, int side, int position) const {
    return has_track(cylinder, side) &&
           ((bytes_[start(cylinder, side) + static_cast<std::size_t>(position / 8)] >> (position % 8)) & 1) != 0;
  }
  void write_bit(int cylinder, int side, int position, bool value);
  // One byte of a sector, for a controller that passes whole bytes.
  void write_byte(int cylinder, int side, int number, int offset, std::uint8_t value);

  // A sector's bytes, from its hole on. For reading an image into it and out of it.
  [[nodiscard]] std::span<const std::uint8_t> sector(int cylinder, int side, int number) const;
  [[nodiscard]] std::span<std::uint8_t> sector_to_fill(int cylinder, int side, int number);
  // All its sectors' bytes in order.
  [[nodiscard]] std::span<const std::uint8_t> bytes() const { return bytes_; }
  // What it holds now is what it was before any write.
  void finish_loading() { original_ = bytes_; }

  [[nodiscard]] bool has_writes() const;
  // The tracks written since it was loaded; read, they go over the disk as it was then.
  void sync_writes(emu::StateArchive& archive);

  bool write_protected = false;

private:
  [[nodiscard]] std::size_t track_size() const {
    return static_cast<std::size_t>(layout_.sectors) * static_cast<std::size_t>(layout_.sector_bytes);
  }
  [[nodiscard]] std::size_t track_index(int cylinder, int side) const {
    return static_cast<std::size_t>(cylinder) * static_cast<std::size_t>(layout_.sides) +
           static_cast<std::size_t>(side);
  }
  [[nodiscard]] std::size_t start(int cylinder, int side) const { return track_index(cylinder, side) * track_size(); }
  [[nodiscard]] std::size_t sector_start(int cylinder, int side, int number) const {
    return start(cylinder, side) + static_cast<std::size_t>(number) * static_cast<std::size_t>(layout_.sector_bytes);
  }

  Layout layout_;
  std::vector<std::uint8_t> bytes_;
  std::vector<std::uint8_t> original_;
  std::vector<std::uint8_t> written_; // for each track, whether anything was written to it
};

} // namespace vitrine::devices
