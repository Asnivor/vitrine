// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::segaai {

// Turns the data track's sound into bits.
//
// The track is Manchester code: each bit has an edge in its middle, whose direction is the bit, and one before it when
// it is the same as the last. So edges are half a bit's cell apart while the data stays the same and a whole one when
// it changes. The recordings have those moved, by the heads and the tape: a change's first edge comes 0.1 to 0.7 of a
// half early, by the tape, and now and then one alone comes a whole half early or is lost in a loud neighbour's tail.
// So what this tape's changes look like is learnt as it plays, and a reading that the next edge shows to be wrong is
// put right.
//
// Kumon's tapes have 7,100 bits a second and the English ones 4,800. All this was worked out from the recordings, until
// every directory agreed with its sum: the machine's own receiver is a chip that nobody has described.
class TapeReceiver {
public:
  explicit TapeReceiver(int sample_rate = 44100);

  // The next sample: a bit, if one is ready.
  std::optional<bool> feed(int sample);

  // How long half a cell is, in samples and 1/4096s of one.
  static constexpr int kUnit = 4096;
  [[nodiscard]] std::int64_t half_cell() const { return half_cell_; }

  void sync_state(emu::StateArchive& archive);

private:
  void edge(std::int64_t interval, bool rising);
  void between_changes(std::int64_t interval, std::int64_t ratio, bool rising);
  void in_change(std::int64_t ratio, bool rising);
  void begin_change(std::int64_t position, bool rising);
  void turn(bool rising);
  void emit_bit();
  void follow_speed(std::int64_t interval, std::int64_t ratio);

  // Fixed by the sample rate.
  std::int64_t slow_cell_ = 0; // a longer half has its own filter
  std::int64_t shortest_ = 0;  // the speeds it can change to
  std::int64_t longest_ = 0;
  std::int64_t fast_filter_ = 0;
  std::int64_t slow_filter_ = 0;

  // The sound, to edges: one counts when the level has gone some way past it.
  std::int64_t level_ = 0;       // the filter's
  std::int64_t loudness_ = 0;    // the latest peak, dying away
  std::int64_t since_edge_ = 0;  // from the last edge to the last sample
  std::int64_t since_cross_ = 0; // and from where the level last crossed the middle
  bool below_ = false;           // the last edge fell

  // Edges to bits. Positions and ratios are in 1/1024s of half a cell.
  std::int64_t half_cell_ = 0;
  std::int64_t last_interval_ = 0;
  std::int64_t last_ratio_ = 0;
  std::int64_t change_start_ = 0; // how long before a change's first edge, on this tape
  std::int64_t change_end_ = 0;   // how much later than it should a change's last edge comes
  std::int64_t position_ = 0;     // in a change, from the middle of the bit before it
  int change_edges_ = 0;
  int halves_ = 0; // plain halves since a change
  int doubts_ = 0; // changes in a row that began where none can
  int alike_ = 0;  // intervals in a row that agree with one another and not with the speed
  int zeros_ = 0;
  bool changing_ = false;
  bool just_ended_ = false;
  bool at_middle_ = false; // the last edge was a bit's middle
  bool data_ = true;
  bool zero_known_ = false;
  bool zero_rises_ = false;

  // Bits not given yet, the oldest lowest.
  std::uint32_t waiting_ = 0;
  int waiting_count_ = 0;
};

} // namespace vitrine::cores::segaai
