// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The head over a turning track of flux cells, for a controller that works in time rather than in bits. Time is in
// clocks of 14.31818 MHz (157.5 / 11), the Apple II's crystal; a cell is a whole number of 1/176ths of one, as 125 ns,
// the unit image files give cell times in, is 315 of those.
class CellHead {
public:
  // The disk starts turning, or a disk goes in, at `time`.
  void start(std::uint64_t time) { next_ = time * kUnits; }

  // The first transition in (from, to]. False if there is none; `time` runs forward only.
  bool next_flux(const apple_disk::Track* track, unsigned bit_time, std::uint64_t from, std::uint64_t to, std::uint64_t& at);

  // The cell to write at `time`; the next follows it, whatever the writer's own clock makes of the time between.
  std::uint32_t begin_write(const apple_disk::Track& track, unsigned bit_time, std::uint64_t time);
  std::uint32_t next_write_cell(const apple_disk::Track& track, unsigned bit_time, std::uint64_t time);

  // Where the head is, as a fraction of the turn in 65536ths.
  [[nodiscard]] std::uint32_t position(const apple_disk::Track* track, unsigned bit_time, std::uint64_t time);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint64_t kUnits = 176;
  static constexpr std::uint64_t kUnitsPerBitTime = 315;

  // Makes cell_ the first cell that begins after `time`, on a track that may be another than last time's.
  void advance(const apple_disk::Track& track, std::uint64_t cell_time, std::uint64_t time);
  // Past two zero cells the read amplifier's gain has risen until it finds a transition in the noise.
  [[nodiscard]] bool noise(std::uint32_t cell, std::uint64_t turn) const;

  std::uint64_t next_ = 0;    // when cell_ begins, in units
  std::uint64_t turn_ = 0;    // whole turns so far, so that the noise differs from one to the next
  std::uint32_t cell_ = 0;
  std::uint32_t length_ = 0;  // the track's, to keep the angle when the head moves to one of another length
};

} // namespace vitrine::devices
