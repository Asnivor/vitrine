// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <optional>

namespace vitrine::cores::segaai {

// Turns the data track's sound into bits.
//
// The track changes level where a bit cell begins and in its middle while the data stays the same, so its edges are
// half a cell apart; when the data changes there is an edge after one and a half halves, one more for every bit in
// which it changes again, two halves apart, and one and a half again. Kumon's tapes have 7,100 bits a second and the
// English ones 4,800. This was worked out from the recordings: the machine's own receiver is a chip that nobody has
// described.
class TapeReceiver {
public:
  explicit TapeReceiver(int sample_rate = 44100);

  // The next sample: a bit, if one ended in it.
  std::optional<bool> feed(int sample);

  // How long half a cell is, in samples and 1/4096s of one.
  static constexpr int kUnit = 4096;
  [[nodiscard]] std::int64_t half_cell() const { return half_cell_; }

  void sync_state(emu::StateArchive& archive);

private:
  std::optional<bool> edge(std::int64_t interval);
  bool data_bit();
  void follow_speed(std::int64_t interval, std::int64_t ratio);

  // Fixed by the sample rate.
  std::int64_t slow_cell_ = 0; // a longer half has its own filter
  std::int64_t shortest_ = 0;  // the speeds it can change to
  std::int64_t longest_ = 0;
  std::int64_t fast_filter_ = 0;
  std::int64_t slow_filter_ = 0;

  std::int64_t half_cell_ = 0;
  std::int64_t since_edge_ = 0; // from the last edge to the last sample
  std::int64_t level_ = 0;      // the filter's
  std::int64_t last_interval_ = 0;
  bool changing_ = false; // between the first and the last edge of a change
  bool second_half_ = false;
  bool data_ = true;
  int zeros_ = 0;
  int alike_ = 0; // intervals in a row that agree with one another and not with the speed
};

} // namespace vitrine::cores::segaai
