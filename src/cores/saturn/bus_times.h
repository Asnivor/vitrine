// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::saturn {

// When the bus of the two SH-2s is taken. One of them may ask for it a little before the other has come as far, so the
// last turns are kept: the one behind finds the gaps between them, and waits as it would have.
class BusTimes {
public:
  // From `time` on, for so many clocks: when that ends.
  std::int64_t take(std::int64_t time, int clocks) {
    if (time >= free_) { // after all others
      if (time == free_ && count_ != 0) {
        last().to = time + clocks;
      } else {
        add(count_, {time, time + clocks});
      }
      return free_ = time + clocks;
    }
    return take_between(time, clocks);
  }
  // After all turns that are known, for whom nobody may come before.
  std::int64_t take_last(std::int64_t time, int clocks) { return take(std::max(time, free_), clocks); }

  void reset() {
    count_ = 0;
    free_ = 0;
  }
  // All but the end of the last one
  void forget_turns() { count_ = 0; }
  void sync_state(emu::StateArchive& archive) {
    std::array<std::int64_t, kMost * 2> times{};
    for (std::size_t index = 0; index < count_; ++index) {
      times[index * 2] = turns_[index].from;
      times[index * 2 + 1] = turns_[index].to;
    }
    archive.sync_array("bus_turns", std::span(times));
    archive.sync("bus_turn_count", count_);
    count_ = std::min(count_, static_cast<std::uint32_t>(kMost));
    for (std::size_t index = 0; index < count_; ++index) {
      turns_[index] = {times[index * 2], times[index * 2 + 1]};
    }
  }
  // The end of the last one, which states have had from the start
  [[nodiscard]] std::int64_t& free() { return free_; }

private:
  static constexpr std::size_t kMost = 16;
  struct Turn {
    std::int64_t from = 0, to = 0;
  };
  Turn& last() { return turns_[count_ - 1]; }
  // The oldest is forgotten when there is no more room.
  void add(std::size_t at, Turn turn) {
    if (count_ == kMost) {
      if (at == 0) {
        return;
      }
      std::copy(turns_.begin() + 1, turns_.begin() + static_cast<std::ptrdiff_t>(at), turns_.begin());
      turns_[at - 1] = turn;
      return;
    }
    std::copy_backward(turns_.begin() + static_cast<std::ptrdiff_t>(at),
                       turns_.begin() + static_cast<std::ptrdiff_t>(count_),
                       turns_.begin() + static_cast<std::ptrdiff_t>(count_) + 1);
    turns_[at] = turn;
    ++count_;
  }
  std::int64_t take_between(std::int64_t time, int clocks) {
    std::size_t at = 0;
    for (; at < count_; ++at) {
      if (time + clocks <= turns_[at].from) {
        add(at, {time, time + clocks});
        return time + clocks;
      }
      time = std::max(time, turns_[at].to);
    }
    return take(std::max(time, free_), clocks);
  }

  std::array<Turn, kMost> turns_{};
  std::uint32_t count_ = 0;
  std::int64_t free_ = 0;
};

} // namespace vitrine::cores::saturn
