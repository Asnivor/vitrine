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
      times[index * 2] = turn(index).from;
      times[index * 2 + 1] = turn(index).to;
    }
    archive.sync_array("bus_turns", std::span(times));
    archive.sync("bus_turn_count", count_);
    count_ = std::min(count_, static_cast<std::uint32_t>(kMost));
    oldest_ = archive.is_reading() ? 0 : oldest_;
    for (std::size_t index = 0; index < count_; ++index) {
      turn(index) = {times[index * 2], times[index * 2 + 1]};
    }
  }
  // The end of the last one, which states have had from the start
  [[nodiscard]] std::int64_t& free() { return free_; }

private:
  static constexpr std::size_t kMost = 16;
  struct Turn {
    std::int64_t from = 0, to = 0;
  };
  // In a ring, from the oldest on
  Turn& turn(std::size_t index) { return turns_[(oldest_ + index) % kMost]; }
  Turn& last() { return turn(count_ - 1); }
  // The oldest is forgotten when there is no more room.
  void add(std::size_t at, Turn added) {
    if (count_ == kMost) {
      if (at == 0) {
        return;
      }
      ++oldest_;
      --at;
    } else {
      ++count_;
    }
    for (std::size_t index = count_ - 1; index > at; --index) {
      turn(index) = turn(index - 1);
    }
    turn(at) = added;
  }
  std::int64_t take_between(std::int64_t time, int clocks) {
    std::size_t at = count_;
    while (at != 0 && turn(at - 1).to > time) { // those before are over
      --at;
    }
    for (; at < count_; ++at) {
      if (time + clocks <= turn(at).from) {
        add(at, {time, time + clocks});
        return time + clocks;
      }
      time = std::max(time, turn(at).to);
    }
    return take(std::max(time, free_), clocks);
  }

  std::array<Turn, kMost> turns_{};
  std::uint32_t count_ = 0, oldest_ = 0;
  std::int64_t free_ = 0;
};

} // namespace vitrine::cores::saturn
