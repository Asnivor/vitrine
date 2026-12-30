// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string_view>

namespace vitrine::cores::saturn {

// A clock of a fixed rate beside the processors', whose rate can change: `own` of its clocks pass in `others` of
// theirs.
class Follower {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  Follower(std::int64_t own, std::int64_t others) : own_(own), others_(others) {}

  void restart() { time_ = rest_ = synced_ = 0; }
  void set_rate(std::int64_t others) {
    rest_ = std::min(rest_, others - 1);
    others_ = others;
  }
  void run_to(std::int64_t moment) {
    if (moment > synced_) {
      rest_ += (moment - synced_) * own_;
      time_ += rest_ / others_;
      rest_ %= others_;
      synced_ = moment;
    }
  }
  [[nodiscard]] std::int64_t now() const { return time_; }
  // The processors' time when this clock will be at `own`.
  [[nodiscard]] std::int64_t moment(std::int64_t own) const {
    constexpr std::int64_t kFarAway = 1'000'000'000; // more than anything waits
    if (own <= time_) {
      return synced_;
    }
    if (own - time_ > kFarAway) {
      return kNever;
    }
    return synced_ + ((own - time_) * others_ - rest_ + own_ - 1) / own_;
  }

  void sync_state(emu::StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      archive.sync("time", time_);
      archive.sync("rest", rest_);
      archive.sync("synced", synced_);
      if (archive.is_reading() && (rest_ < 0 || rest_ >= others_)) {
        throw emu::StateError("saturn: a clock is out of its range");
      }
    });
  }

private:
  const std::int64_t own_;
  std::int64_t others_;
  std::int64_t time_ = 0, rest_ = 0, synced_ = 0;
};

} // namespace vitrine::cores::saturn
