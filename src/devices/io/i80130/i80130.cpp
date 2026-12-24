// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i80130/i80130.h"

#include <algorithm>
#include <climits>
#include <cstddef>

namespace vitrine::devices {
namespace {

constexpr int kTimerPorts = 8;

// The gates are tied high.
void open_gates(I8253& timers) {
  for (int channel = 0; channel < 3; ++channel) {
    timers.gate(channel, true);
  }
}

} // namespace

void I80130::reset() {
  interrupts_.reset();
  timers_.reset();
  open_gates(timers_);
}

std::uint8_t I80130::read(int port) {
  port &= 15;
  if (port >= kTimerPorts) {
    return timers_.read(port >> 1 & 3);
  }
  return port < 4 ? interrupts_.read(port >> 1) : std::uint8_t{0};
}

void I80130::write(int port, std::uint8_t value) {
  port &= 15;
  if (port >= kTimerPorts) {
    timers_.write(port >> 1 & 3, value);
    for (std::size_t channel = 0; channel < inputs_.size(); ++channel) {
      if (inputs_[channel] >= 0) {
        interrupts_.set_request(inputs_[channel], timers_.output(static_cast<int>(channel)));
      }
    }
  } else if (port < 4) {
    interrupts_.write(port >> 1, value);
  }
}

void I80130::run_to(std::int64_t clock) {
  for (std::size_t index = 0; index < inputs_.size(); ++index) {
    const int channel = static_cast<int>(index);
    std::int64_t left = clock - clock_;
    while (left > 0) {
      const int most = static_cast<int>(std::min<std::int64_t>(left, INT_MAX));
      const int quiet = std::min(timers_.quiet_clocks(channel), most);
      if (quiet > 0) {
        timers_.skip(channel, quiet);
        left -= quiet;
        continue;
      }
      // A pulse may be a single clock long, and the interrupt controller has to see it.
      static_cast<void>(timers_.clock(channel));
      --left;
      if (inputs_[index] >= 0) {
        interrupts_.set_request(inputs_[index], timers_.output(channel));
      }
    }
  }
  clock_ = std::max(clock_, clock);
}

std::int64_t I80130::next_event() const {
  std::int64_t next = INT64_MAX;
  for (int channel = 0; channel < static_cast<int>(inputs_.size()); ++channel) {
    const int clocks = timers_.clocks_to_change(channel);
    if (clocks != INT_MAX) {
      next = std::min(next, clock_ + std::max(clocks, 1));
    }
  }
  return next;
}

int I80130::run_baud_to(std::int64_t clock) {
  int falls = 0;
  while (baud_clock_ < clock) {
    const int most = static_cast<int>(std::min<std::int64_t>(clock - baud_clock_, INT_MAX));
    const int quiet = std::min(timers_.quiet_clocks(kBaud), most);
    if (quiet > 0) {
      timers_.skip(kBaud, quiet);
      baud_clock_ += quiet;
    } else {
      falls += timers_.clock(kBaud);
      ++baud_clock_;
    }
  }
  return falls;
}

std::uint8_t I80130::acknowledge() {
  static_cast<void>(interrupts_.inta());
  return interrupts_.inta();
}

void I80130::sync_state(emu::StateArchive& archive) {
  archive.section("80130", 1, [&] {
    archive.sync("clock", clock_);
    archive.sync("baud_clock", baud_clock_);
    interrupts_.sync_state(archive);
    timers_.sync_state(archive);
  });
}

} // namespace vitrine::devices
