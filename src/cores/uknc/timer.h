// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) UKNCBTL contributors
// Derived from: UKNCBTL emulator/emubase/Board.cpp (the programmable timer)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/uknc/channels.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::uknc {

// The peripheral processor's timer: twelve bits counting down in steps of 2, 4, 8 or 16 us. It drives the speaker, and
// an edge on the tape stops it, which is how the ROM measures a tape's pulses.
class Timer {
public:
  void reset() { *this = {}; }

  // Every 2 us. True if the count moved.
  bool tick(VectorRequests& requests) {
    if ((status_ & kRun) == 0 || (status_ & kEvent) != 0) {
      return false;
    }
    if (++divider_ < (1 << ((status_ >> 1) & 3))) {
      return false;
    }
    divider_ = 0;
    count_ = static_cast<std::uint16_t>((count_ - 1) & kMask);
    if (count_ == 0) {
      status_ = static_cast<std::uint16_t>(status_ | kZero | ((status_ & kZero) != 0 ? kOverrun : 0));
      if ((status_ & kEnable) != 0) {
        constexpr std::size_t kNumber = 2;
        constexpr std::uint16_t kVector = 0304;
        requests.raise(kNumber, kVector);
      }
      count_ = reload_;
    }
    return true;
  }
  void tape_edge() { status_ |= kEvent; }

  // The ticks still to come before the count reaches zero, for a loop of the tape's loader taken out.
  [[nodiscard]] int ticks_to_zero() const {
    const int step = 1 << ((status_ >> 1) & 3);
    return (count_ == 0 ? kMask + 1 : count_) * step - divider_;
  }

  [[nodiscard]] std::uint16_t count() const { return count_; }
  std::uint16_t read_count() { // 177714
    const std::uint16_t value = count_;
    if ((status_ & (kZero | kEvent)) != 0) {
      status_ = static_cast<std::uint16_t>(status_ & ~(kZero | kEvent));
      count_ = reload_;
    }
    return value;
  }
  [[nodiscard]] std::uint16_t reload() const { return reload_; }
  void write_reload(std::uint16_t value) { // 177712
    reload_ = value & kMask;
    if ((status_ & kRun) == 0) {
      count_ = reload_;
    }
  }
  [[nodiscard]] std::uint16_t peek_status() const { return status_; }
  std::uint16_t read_status() { // 177710
    const std::uint16_t value = status_;
    status_ = static_cast<std::uint16_t>(status_ & ~kOverrun);
    return value;
  }
  void write_status(std::uint16_t value) {
    constexpr std::uint16_t kKept = kZero | kEvent | kOverrun;
    if ((value & kRun) != 0 && (status_ & kRun) == 0) {
      count_ = reload_;
    }
    status_ = static_cast<std::uint16_t>((status_ & kKept) | (value & ~kKept));
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("timer", 1, [&] {
      archive.sync("count", count_);
      archive.sync("reload", reload_);
      archive.sync("status", status_);
      archive.sync("divider", divider_);
    });
  }

private:
  static constexpr std::uint16_t kMask = 07777;
  static constexpr std::uint16_t kRun = 0001;
  static constexpr std::uint16_t kOverrun = 0010;
  static constexpr std::uint16_t kEvent = 0040;
  static constexpr std::uint16_t kEnable = 0100;
  static constexpr std::uint16_t kZero = 0200;

  std::uint16_t count_ = 0;
  std::uint16_t reload_ = 0;
  std::uint16_t status_ = 0;
  int divider_ = 0;
};

} // namespace vitrine::cores::uknc
