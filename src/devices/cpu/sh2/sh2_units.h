// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SH7604's units that work beside its program: the divider, two timers and the serial line. Times are the
// processor's clocks. Each says when it next needs to be looked at.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <limits>

namespace vitrine::devices {

inline constexpr std::int64_t kSh2Never = std::numeric_limits<std::int64_t>::max();

// 64 bits by 32, with their signs.
class Sh2Divider {
public:
  void reset() { *this = {}; }
  // `offset` is from FFFFFF00h, of a long word.
  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint32_t value, std::int64_t time);
  // Whoever asks for the result earlier waits.
  [[nodiscard]] std::int64_t ready() const { return ready_; }
  [[nodiscard]] bool interrupt() const { return overflow_ && wants_interrupt_; }
  [[nodiscard]] std::uint8_t vector() const { return static_cast<std::uint8_t>(vector_ & 0x7F); }
  void sync_state(emu::StateArchive& archive);

private:
  void divide(std::int64_t dividend, std::int64_t time);

  std::uint32_t divisor_ = 0;
  std::uint32_t high_ = 0;
  std::uint32_t low_ = 0;
  std::uint32_t vector_ = 0;
  bool overflow_ = false;
  bool wants_interrupt_ = false;
  std::int64_t ready_ = 0;
};

// The free-running timer: a counter of 16 bits, two values to compare it with.
class Sh2FreeTimer {
public:
  void reset(std::int64_t time);
  // `offset` is from FFFFFE10h, of a byte.
  [[nodiscard]] std::uint8_t read(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint8_t value, std::int64_t time);
  void run_to(std::int64_t time);
  // The pin that copies the counter.
  void capture(std::int64_t time);
  [[nodiscard]] std::int64_t due() const;
  // When a flag may come, though nobody asked for an interrupt.
  [[nodiscard]] std::int64_t next_flag() const;
  [[nodiscard]] bool capture_interrupt() const { return (status_ & enabled_ & 0x80) != 0; }
  [[nodiscard]] bool match_interrupt() const { return (status_ & enabled_ & 0x0C) != 0; }
  [[nodiscard]] bool overflow_interrupt() const { return (status_ & enabled_ & 0x02) != 0; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int period() const;
  [[nodiscard]] std::uint32_t steps_to(std::uint32_t value) const;
  [[nodiscard]] std::uint32_t steps_to_next() const;

  std::int64_t reached_ = 0;
  std::uint16_t count_ = 0;
  std::uint16_t match_a_ = 0xFFFF;
  std::uint16_t match_b_ = 0xFFFF;
  std::uint16_t captured_ = 0;
  std::uint8_t enabled_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t outputs_ = 0;
  std::uint8_t held_ = 0; // a word's other half
};

// The watchdog, which programs use as a timer of 8 bits.
class Sh2Watchdog {
public:
  void reset(std::int64_t time);
  [[nodiscard]] std::uint8_t read(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t due() const;
  [[nodiscard]] bool interrupt() const { return (control_ & 0xC0) == 0x80; }
  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int shift() const;

  std::int64_t reached_ = 0;
  std::uint8_t count_ = 0;
  std::uint8_t control_ = 0; // 80h over, 40h as a watchdog, 20h runs, the clock's divisor
  std::uint8_t reset_ = 0;
};

// The serial line, by whole bytes.
class Sh2Serial {
public:
  void reset();
  [[nodiscard]] std::uint8_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint8_t value, std::int64_t time);
  // At its time: a byte has gone out.
  [[nodiscard]] bool take_sent(std::int64_t time, std::uint8_t& value);
  void receive(std::uint8_t value);
  [[nodiscard]] std::int64_t due() const { return done_; }
  [[nodiscard]] bool error_interrupt() const { return (status_ & 0x38) != 0 && (control_ & 0x40) != 0; }
  [[nodiscard]] bool receive_interrupt() const { return (status_ & control_ & 0x40) != 0; }
  [[nodiscard]] bool send_interrupt() const { return (status_ & control_ & 0x80) != 0; }
  [[nodiscard]] bool end_interrupt() const { return (status_ & control_ & 0x04) != 0; }
  void sync_state(emu::StateArchive& archive);

private:
  void start(std::int64_t time);

  std::uint8_t mode_ = 0;
  std::uint8_t rate_ = 0xFF;
  std::uint8_t control_ = 0;
  std::uint8_t out_ = 0xFF;
  std::uint8_t shifting_ = 0xFF;
  std::uint8_t status_ = 0x84;
  std::uint8_t in_ = 0;
  std::int64_t done_ = kSh2Never;
};

} // namespace vitrine::devices
