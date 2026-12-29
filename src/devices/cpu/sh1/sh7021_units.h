// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SH7021's own units beside its program: the five timers and the refresh of outside memory. Times are the
// processor's clocks. The watchdog and the serial lines are the SH7604's (devices/cpu/sh2/sh2_units.h).

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Hitachi's "integrated timer pulse unit": five counters of 16 bits, each with two values to compare with. Pins, and
// timers that work together, are not here.
class Sh7021Timers {
public:
  static constexpr std::size_t kTimers = 5;

  void reset();
  // `offset` is from 05FFFF00h.
  [[nodiscard]] std::uint8_t read(std::uint32_t offset, std::int64_t time);
  [[nodiscard]] std::uint16_t read_word(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint8_t value, std::int64_t time);
  void write_word(std::uint32_t offset, std::uint16_t value, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t due() const;
  // The first of a timer's interrupts that is asked for: 0 and 1 for its two values, 2 as it wraps, -1 for none.
  [[nodiscard]] int request(std::size_t timer) const;
  // Its first value's flag, which DMA answers.
  [[nodiscard]] bool first_match(std::size_t timer) const {
    return (timers_[timer].flags & timers_[timer].enabled & 1) != 0;
  }
  void answer_first_match(std::size_t timer) { timers_[timer].flags &= 0xFE; }
  void sync_state(emu::StateArchive& archive);

private:
  struct Timer {
    std::int64_t from = 0; // when it had `count`
    std::uint16_t count = 0;
    std::uint16_t held = 0; // what shows until `from`
    std::array<std::uint16_t, 2> match{0xFFFF, 0xFFFF};
    bool runs = false;
    std::uint8_t control = 0;
    std::uint8_t outputs = 0;
    std::uint8_t enabled = 0;
    std::uint8_t flags = 0;
    std::uint8_t seen = 0; // flags that have been read since they were set: only those can be cleared

    [[nodiscard]] int shift() const { return control & 3; }
    [[nodiscard]] std::uint32_t target() const;
    [[nodiscard]] std::int64_t due() const;
    [[nodiscard]] std::uint16_t now(std::int64_t time) const;
    void settle(std::int64_t time);
    void run_to(std::int64_t time);
  };
  struct Place {
    int timer;
    std::uint32_t reg;
  };
  [[nodiscard]] static Place find(std::uint32_t offset);

  std::array<Timer, kTimers> timers_{};
  std::uint8_t running_ = 0;
  std::uint8_t together_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t outputs_ = 0;
  std::uint8_t last_written_ = 0; // the lower half of a word that is read from two registers of a byte
};

// What refreshes the dynamic memory outside, and counts.
class Sh7021Refresh {
public:
  void reset(std::int64_t time);
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t time); // from 05FFFFACh
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t due() const;
  [[nodiscard]] bool interrupt() const { return (control_ & 0xC0) == 0xC0; }
  // Clocks between two refreshes, 0 for none, and when the last one before `time` began.
  [[nodiscard]] std::int64_t period() const { return (refresh_ & 0x80) != 0 ? period_ : 0; }
  [[nodiscard]] std::int64_t last(std::int64_t time) const { return time - (time - from_) % period_; }
  void sync_state(emu::StateArchive& archive);

private:
  void settle();

  std::uint8_t refresh_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t count_ = 0;
  std::uint8_t match_ = 0xFF;
  bool seen_ = false;
  std::int64_t from_ = 0;  // when the count was 0
  std::int64_t shown_ = 0; // the match up to which the flag has been set
  std::int64_t period_ = 0;
};

} // namespace vitrine::devices
