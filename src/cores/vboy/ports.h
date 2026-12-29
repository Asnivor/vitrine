// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace vitrine::cores::vboy {

// The small parts beside the Virtual Boy's processor, from 2000000h on: a timer, the reader of the game pad, the plug
// for a cable to a second console. Time is in clocks of 20 MHz. Bits that have no use read as ones.
constexpr int kNever = std::numeric_limits<int>::max();

// Counts down every 20 or 100 microseconds, and asks for an interrupt as it gets to nought.
class Timer {
public:
  void reset() { *this = Timer{}; }

  [[nodiscard]] std::uint8_t counter(bool high) const { return static_cast<std::uint8_t>(high ? count_ >> 8 : count_); }
  // The whole of the new value is loaded, whichever half is written.
  void write_reload(bool high, std::uint8_t value) {
    reload_ = static_cast<std::uint16_t>(high ? (reload_ & 0x00FF) | value << 8 : (reload_ & 0xFF00) | value);
    tick_ = 0;
    phase_ = 0;
    set_count(reload_);
  }
  [[nodiscard]] std::uint8_t control() const {
    return static_cast<std::uint8_t>(0xE0 | kClears | control_ | (zero_ ? kZero : 0));
  }
  void write_control(std::uint8_t value) {
    const bool was_on = (control_ & kOn) != 0;
    const bool goes_off = was_on && (value & kOn) == 0;
    if ((value & kClears) != 0 && !goes_off && (count_ != 0 || !was_on)) {
      zero_ = asks_ = false;
    }
    if ((value & kAsks) == 0) {
      asks_ = false;
    }
    const bool faster = (control_ & kFast) == 0 && (value & kFast) != 0;
    control_ = value & (kFast | kAsks | kOn);
    if (faster && tick_ != 0 && (control_ & kOn) != 0) {
      count();
    }
  }

  void advance(int clocks) {
    phase_ += clocks;
    while (phase_ >= kTickClocks) {
      phase_ -= kTickClocks;
      tick_ = (tick_ + 1) % kSlowTicks;
      if ((control_ & kOn) != 0 && ((control_ & kFast) != 0 || tick_ == 0)) {
        count();
      }
    }
  }
  [[nodiscard]] int clocks_to_event() const { return (control_ & kOn) != 0 ? kTickClocks - phase_ : kNever; }
  [[nodiscard]] bool interrupt() const { return asks_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("timer", 1, [&] {
      archive.sync("count", count_);
      archive.sync("reload", reload_);
      archive.sync("control", control_);
      archive.sync("zero", zero_);
      archive.sync("asks", asks_);
      archive.sync("tick", tick_);
      archive.sync("phase", phase_);
    });
  }

private:
  static constexpr unsigned kOn = 0x01, kZero = 0x02, kClears = 0x04, kAsks = 0x08, kFast = 0x10;
  static constexpr int kTickClocks = 400;
  static constexpr int kSlowTicks = 5;

  void count() {
    if (count_ == 0) {
      count_ = reload_; // a clock of its own; and nought here asks for nothing
      zero_ = zero_ || count_ == 0;
    } else {
      set_count(static_cast<std::uint16_t>(count_ - 1));
    }
  }
  void set_count(std::uint16_t value) {
    const bool gets_there = count_ != 0 && value == 0;
    count_ = value;
    if (value == 0 && (control_ & kOn) != 0) {
      zero_ = true;
    }
    if (gets_there && (control_ & kAsks) != 0) {
      asks_ = true;
    }
  }

  std::uint16_t count_ = 0xFFFF;
  std::uint16_t reload_ = 0;
  std::uint8_t control_ = 0;
  bool zero_ = false;
  bool asks_ = false;
  int tick_ = 0;
  int phase_ = 0;
};

// The game pad sends sixteen bits, one after another: by itself, or for a program that makes the clock.
class PadPort {
public:
  void reset() { *this = PadPort{}; }

  // Returns whether the pad's buttons were looked at; they are `held` then.
  bool write_control(std::uint8_t value, std::uint16_t held) {
    bool looked = false;
    if ((value & kAborts) != 0) {
      left_ = 0;
    } else if ((value & kReads) != 0 && left_ == 0) {
      left_ = kReadClocks;
      latched_ = held;
      looked = true;
    }
    if ((value & kLatches) != 0) {
      latched_ = held;
      sent_ = 0;
      looked = true;
    } else if ((control_ & kClock) != 0 && (value & kClock) == 0 && sent_ < kBits) {
      ++sent_;
      if (sent_ == kBits) {
        data_ = latched_;
      }
    }
    control_ = value & (kSilent | kLatches | kClock | kAborts);
    return looked;
  }
  [[nodiscard]] std::uint8_t control() const {
    return static_cast<std::uint8_t>(0x48 | kReads | control_ | (left_ > 0 ? kReading : 0));
  }
  [[nodiscard]] std::uint8_t data(bool high) const { return static_cast<std::uint8_t>(high ? data_ >> 8 : data_); }

  void advance(int clocks) {
    if (left_ > 0) {
      left_ = std::max(left_ - clocks, 0);
      if (left_ == 0) {
        data_ = latched_;
      }
    }
  }
  [[nodiscard]] int clocks_to_event() const { return left_ > 0 ? left_ : kNever; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("pad", 1, [&] {
      archive.sync("control", control_);
      archive.sync("data", data_);
      archive.sync("latched", latched_);
      archive.sync("sent", sent_);
      archive.sync("left", left_);
    });
  }

private:
  static constexpr unsigned kAborts = 0x01, kReading = 0x02, kReads = 0x04, kClock = 0x10, kLatches = 0x20,
                            kSilent = 0x80;
  static constexpr int kReadClocks = 10'240; // 512 microseconds
  static constexpr int kBits = 16;

  std::uint8_t control_ = 0;
  std::uint16_t data_ = 0;
  std::uint16_t latched_ = 0;
  int sent_ = 0; // of the program's own clocks
  int left_ = 0; // of the console's
};

// The plug, with nothing in it.
class LinkPort {
public:
  void reset() { *this = LinkPort{}; }

  void write(unsigned which, std::uint8_t value) {
    if (which == 0) {
      control_ = value & (kSilent | kOutsideClock);
      ended_ = ended_ && (value & kSilent) == 0;
      if ((value & kStarts) != 0 && left_ == 0 && !waits_) {
        waits_ = true;
      }
      if (waits_ && (control_ & kOutsideClock) == 0) { // nobody else gives a clock
        waits_ = false;
        left_ = kByteClocks;
      }
    } else if (which == 1) {
      signals_ = value & (kSilent | kLevel | kSignal | kWritten);
      matched_ = matched_ && (value & kSilent) == 0;
    } else if (which == 2) {
      sends_ = value;
    }
  }
  [[nodiscard]] std::uint8_t read(unsigned which) const {
    switch (which) {
    case 0:
      return static_cast<std::uint8_t>(0x6D | control_ | (waits_ || left_ > 0 ? kBusy : 0));
    case 1: // a console by itself sees its own signals
      return static_cast<std::uint8_t>(0x60 | signals_ | (sampled_ ? kSampled : 0) |
                                       ((signals_ & kWritten) != 0 ? kSeen : 0));
    case 2:
      return sends_;
    default:
      return got_;
    }
  }

  void advance(int clocks) {
    if (left_ == 0) {
      return;
    }
    left_ = std::max(left_ - clocks, 0);
    if (left_ != 0) {
      return;
    }
    got_ = 0xFF;
    ended_ = ended_ || (control_ & kSilent) == 0;
    sampled_ = (signals_ & kSignal) != 0 && (signals_ & kWritten) != 0;
    if (sampled_ == ((signals_ & kLevel) != 0) && (signals_ & kSilent) == 0) {
      matched_ = true;
    }
  }
  [[nodiscard]] int clocks_to_event() const { return left_ > 0 ? left_ : kNever; }
  [[nodiscard]] bool interrupt() const { return ended_ || matched_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("link", 1, [&] {
      archive.sync("control", control_);
      archive.sync("signals", signals_);
      archive.sync("sends", sends_);
      archive.sync("got", got_);
      archive.sync("waits", waits_);
      archive.sync("sampled", sampled_);
      archive.sync("ended", ended_);
      archive.sync("matched", matched_);
      archive.sync("left", left_);
    });
  }

private:
  static constexpr unsigned kSilent = 0x80;
  static constexpr unsigned kBusy = 0x02, kStarts = 0x04, kOutsideClock = 0x10;
  static constexpr unsigned kSeen = 0x01, kWritten = 0x02, kSampled = 0x04, kSignal = 0x08, kLevel = 0x10;
  static constexpr int kByteClocks = 3'200; // 160 microseconds

  std::uint8_t control_ = 0;
  std::uint8_t signals_ = kSilent | kLevel | kSignal | kWritten;
  std::uint8_t sends_ = 0;
  std::uint8_t got_ = 0;
  bool waits_ = false;
  bool sampled_ = true;
  bool ended_ = false;
  bool matched_ = false;
  int left_ = 0;
};

} // namespace vitrine::cores::vboy
