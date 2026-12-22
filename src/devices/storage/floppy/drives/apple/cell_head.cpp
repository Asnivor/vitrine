// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/apple/cell_head.h"

namespace vitrine::devices {

void CellHead::advance(const apple_disk::Track& track, std::uint64_t cell_time, std::uint64_t time) {
  if (length_ != track.cells) {
    if (length_ != 0) {
      cell_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(cell_) * track.cells / length_);
    }
    length_ = track.cells;
    cell_ %= length_;
  }
  const std::uint64_t now = time * kUnits;
  if (next_ > now) {
    return;
  }
  const std::uint64_t passed = (now - next_) / cell_time + 1;
  const std::uint64_t cell = cell_ + passed;
  next_ += passed * cell_time;
  turn_ += cell / length_;
  cell_ = static_cast<std::uint32_t>(cell % length_);
}

bool CellHead::noise(std::uint32_t cell, std::uint64_t turn) const {
  // A hash of the place and the turn: the same cell gives the same answer however often it is asked about.
  std::uint64_t value = (turn << 20) ^ cell;
  value *= 0x9E3779B97F4A7C15ull;
  value ^= value >> 29;
  value *= 0xBF58476D1CE4E5B9ull;
  return (value >> 61) < 3; // three in eight
}

bool CellHead::next_flux(const apple_disk::Track* track, unsigned bit_time, std::uint64_t from, std::uint64_t to,
                         std::uint64_t& at) {
  if (track == nullptr || track->cells == 0) {
    return false;
  }
  const std::uint64_t cell_time = kUnitsPerBitTime * bit_time;
  advance(*track, cell_time, from);
  std::uint64_t begins = next_;
  std::uint64_t turn = turn_;
  std::uint32_t cell = cell_;
  // The zeros behind the head.
  constexpr int kQuietCells = 3;
  int zeros = 0;
  for (std::uint32_t back = cell; zeros < kQuietCells; ++zeros) {
    back = back == 0 ? track->cells - 1 : back - 1;
    if (track->bit(back)) {
      break;
    }
  }
  while (begins <= to * kUnits) {
    if (track->bit(cell) || (zeros >= kQuietCells && noise(cell, turn))) {
      at = (begins + kUnits - 1) / kUnits;
      return at <= to;
    }
    ++zeros;
    begins += cell_time;
    if (++cell == track->cells) {
      cell = 0;
      ++turn;
    }
  }
  return false;
}

std::uint32_t CellHead::begin_write(const apple_disk::Track& track, unsigned bit_time, std::uint64_t time) {
  advance(track, kUnitsPerBitTime * bit_time, time);
  return next_write_cell(track, bit_time, time);
}

std::uint32_t CellHead::next_write_cell(const apple_disk::Track& track, unsigned bit_time, std::uint64_t time) {
  if (length_ != track.cells) {
    advance(track, kUnitsPerBitTime * bit_time, time);
  }
  const std::uint32_t cell = cell_;
  next_ = time * kUnits + kUnitsPerBitTime * bit_time;
  if (++cell_ == length_) {
    cell_ = 0;
    ++turn_;
  }
  return cell;
}

std::uint32_t CellHead::position(const apple_disk::Track* track, unsigned bit_time, std::uint64_t time) {
  if (track == nullptr || track->cells == 0) {
    return 0;
  }
  advance(*track, kUnitsPerBitTime * bit_time, time);
  return static_cast<std::uint32_t>((static_cast<std::uint64_t>(cell_) << 16) / length_);
}

void CellHead::sync_state(emu::StateArchive& archive) {
  archive.sync("NextCell", next_);
  archive.sync("Turn", turn_);
  archive.sync("Cell", cell_);
  archive.sync("TrackLength", length_);
  if (archive.is_reading() && length_ != 0 && cell_ >= length_) {
    throw emu::StateError("disk head position out of range");
  }
}

} // namespace vitrine::devices
