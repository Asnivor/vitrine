// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fp1100/tape_interface.h"

#include <array>
#include <cstddef>

namespace vitrine::cores::fp1100 {
namespace {

constexpr std::uint8_t kLong = 48; // 625 us: between a period of 2400 Hz and one of 1200 Hz

} // namespace

void TapeInterface::reset() { *this = TapeInterface(); }

void TapeInterface::tick(bool signal) {
  ++time_;
  if (restart_) {
    since_ = 0;
  } else if (since_ < kLong) {
    ++since_;
  }
  const bool rose = signal && !signal_;
  const bool fell = !signal && signal_;
  const bool overdue = since_ >= kLong;
  const bool before = is_one_;
  if (overdue) {
    is_one_ = false;
  } else if (rose) {
    is_one_ = true;
  }
  if (is_one_ != before) {
    waves_ = 0;
  } else if (fell) {
    ++waves_;
  }
  restart_ = rose;
  signal_ = signal;

  const bool slow = (control_ & k300Baud) != 0;
  if (saving()) {
    clock_ = (time_ >> (slow ? 7 : 5) & 1) != 0;
  } else if (slow) {
    clock_ = (waves_ >> (data() ? 2 : 1) & 1) != 0;
  } else {
    clock_ = data() ? (waves_ & 1) == 0 : !overdue;
  }
}

void TapeInterface::sync_state(emu::StateArchive& archive) {
  archive.section("tape_interface", 1, [&] {
    archive.sync("control", control_);
    archive.sync("time", time_);
    archive.sync("signal", signal_);
    archive.sync("restart", restart_);
    archive.sync("since", since_);
    archive.sync("is_one", is_one_);
    archive.sync("waves", waves_);
    archive.sync("clock", clock_);
  });
}

void turn_upright(std::vector<devices::TapeBlock>& blocks) {
  // A period of neither tone: half of each, 625 us, in the blocks' 3.5 MHz.
  constexpr std::int64_t kShortest = 540 * 7 / 2;
  constexpr std::int64_t kLongest = 720 * 7 / 2;
  std::array<int, 2> mixed{}; // the periods of neither tone, between falls and between rises
  for (const auto& block : blocks) {
    std::array<std::int64_t, 2> changed{}; // when it last fell and rose
    std::int64_t time = 0;
    bool level = block.initial_level;
    for (std::size_t index = 0; index < block.periods.size(); ++index) {
      const bool next = index < block.levels.size() ? block.levels[index] != 0 : !level;
      if (next != level) {
        const std::size_t edge = next ? 1 : 0;
        const std::int64_t period = time - changed[edge];
        mixed[edge] += period > kShortest && period < kLongest ? 1 : 0;
        changed[edge] = time;
      }
      level = next;
      time += block.periods[index];
    }
  }
  if (mixed[1] <= mixed[0]) {
    return;
  }
  for (auto& block : blocks) {
    block.initial_level = !block.initial_level;
    for (std::uint8_t& level : block.levels) {
      level ^= 1;
    }
  }
}

} // namespace vitrine::cores::fp1100
