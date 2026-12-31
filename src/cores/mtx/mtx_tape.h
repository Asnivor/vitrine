// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/tape_block.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::mtx {

// The MTX's cassette signal, as its ROM writes it (OS ROM &0AAE-&0B0D, timed by CTC channel 1 counting the
// 4 MHz / 13 clock, its time constant 64 at the ROM's default speed): every interrupt period P (832 cycles of
// the 4 MHz CPU) the output may change. A record is 1500 cycles of P low and P high (the leader), a sync (the
// last high half a period longer, then 3P low), then its bytes, least significant bit first, each bit P high and
// P low for a 0, 2P and 2P for a 1. The loader times every other half-cycle against a threshold of 80 passes of
// its 14-cycle loop (1120 cycles, about 1.35P). The motor (port &1F: &AA on, &55 off) runs only while a record
// is read or written.
inline constexpr int kPeriodCycles = 832;
inline constexpr int kPeriodTstates = 728;  // P in tape T-states (3.5 MHz)
inline constexpr int kLeaderCycles = 1500;

// One record (a block of a deck) of `data`, as the ROM saves it, the line left high a half-second after it.
[[nodiscard]] devices::TapeBlock mtx_record(std::span<const std::uint8_t> data, std::string title);

// A clean MTX recording written back as the records of a .MTX file. A damaged recording has no file.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_mtx_tape(std::span<const devices::TapeBlock> blocks);

// The name in a .MTX file's header (trailing spaces dropped), or empty.
[[nodiscard]] std::string mtx_tape_name(std::span<const std::uint8_t> data);

// A .MTX file played as a tape. The file is what the ROM's SAVE wrote, its records joined with nothing to show
// where one ends (MEMU's and MAME's format); LOAD reads it record by record, a length at a time it works out as
// it goes (the name, the system variables, the program, then the variables page by page). So the tape is played
// as MEMU plays it: each time the motor starts, a record begins (a leader, the sync) with the next byte not yet
// read, and when the motor stops, the bytes the machine has had are behind the head. Time is the CPU's cycles.
class MtxTapeStream {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  void load(std::span<const std::uint8_t> data);
  void eject();
  [[nodiscard]] bool loaded() const { return !data_.empty(); }
  [[nodiscard]] std::span<const std::uint8_t> data() const { return data_; }

  void play(std::int64_t cycle);
  void stop(std::int64_t cycle);
  void rewind();
  [[nodiscard]] bool playing() const { return playing_; }
  // The next byte a record will start with (where the head is), and the file's length.
  [[nodiscard]] std::size_t position() const { return pos_; }
  void set_position(std::size_t pos) { pos_ = std::min(pos, data_.size()); }

  // The line at `cycle` (the stream brought up to it), and the cycle of its next edge (kNever: none coming).
  bool level(std::int64_t cycle);
  [[nodiscard]] std::int64_t next_edge() const;
  // The tape moved on `cycles` at once, short of its next edge (loader acceleration).
  void advance(std::int64_t cycle, std::int64_t cycles);

  // The bytes the head is on, taken at once (flash loading): up to `count` from the head, which moves past them.
  [[nodiscard]] std::span<const std::uint8_t> take(std::size_t count);

  void sync_state(emu::StateArchive& ar);

private:
  // The halves of a record from the motor's start: a lead-in, the leader, the sync, then 16 per byte; the
  // half's length (cycles) and level; past the data the line stays high (length 0: no more edges).
  static constexpr int kLeadIn = 0, kLeader = 1, kSync = kLeader + 2 * kLeaderCycles, kData = kSync + 1;
  [[nodiscard]] std::int64_t half_length(std::int64_t half) const;
  [[nodiscard]] bool half_level(std::int64_t half) const;

  std::vector<std::uint8_t> data_;
  std::size_t pos_ = 0;
  bool playing_ = false;
  std::int64_t half_ = 0;        // the half the line is in
  std::int64_t half_start_ = 0;  // when it began
};

} // namespace vitrine::cores::mtx
