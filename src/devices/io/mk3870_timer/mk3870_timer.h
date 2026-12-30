// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The timer of Mostek's MK3870, the F8 in one chip: eight bits counting down, a register that they start again from, a
// prescaler, and an interrupt at 020h. Ports 6 and 7 are its. Times are in the CPU's clock, half of the crystal's.
//
// Source: the 3870's technical manual in Mostek's 3870/F8 Microcomputer Data Book (1981), section 5.
class Mk3870Timer {
public:
  void reset() {
    count_ = 0;
    constant_ = 0;
    prescale_ = 0;
    counting_ = false;
    enabled_ = false;
    request_ = false;
    next_ = 0;
  }

  // Port 6, which reads as the level of the external interrupt's pin alone. Nothing is on that here, so it is high, and
  // the ways to count or measure pulses on it do nothing.
  [[nodiscard]] static constexpr std::uint8_t read_control() { return 0x80; }
  void write_control(std::uint8_t value, std::int64_t now) {
    run_to(now);
    const int prescale = ((value & 0x20) != 0 ? 2 : 1) * ((value & 0x40) != 0 ? 5 : 1) * ((value & 0x80) != 0 ? 20 : 1);
    const bool counting = (value & 0x08) != 0 && (value & 0x10) == 0 && prescale > 1;
    enabled_ = (value & 0x02) != 0;
    if (counting && (!counting_ || prescale != prescale_)) {
      next_ = now + prescale; // stopping it empties the prescaler
    }
    counting_ = counting;
    prescale_ = prescale;
  }

  [[nodiscard]] std::uint8_t read_timer(std::int64_t now) {
    run_to(now);
    return count_;
  }
  void write_timer(std::uint8_t value, std::int64_t now) {
    run_to(now);
    constant_ = value;
    count_ = value;
    request_ = false;
    next_ = now + prescale_;
  }

  void run_to(std::int64_t now) {
    while (counting_ && next_ <= now) {
      next_ += prescale_;
      if (count_ == 1) {
        count_ = constant_;
        request_ = true;
      } else {
        --count_; // from 0 there are 256 to go
      }
    }
  }

  // The request is kept while it isn't enabled.
  [[nodiscard]] bool interrupt() const { return request_ && enabled_; }
  std::uint16_t acknowledge() {
    constexpr std::uint16_t kVector = 0x0020;
    request_ = false;
    return kVector;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("MK3870_timer", 1, [&] {
      archive.sync("count", count_);
      archive.sync("constant", constant_);
      archive.sync("prescale", prescale_);
      archive.sync("counting", counting_);
      archive.sync("enabled", enabled_);
      archive.sync("request", request_);
      archive.sync("next", next_);
    });
  }

private:
  std::uint8_t count_ = 0;
  std::uint8_t constant_ = 0;
  int prescale_ = 0;
  bool counting_ = false;
  bool enabled_ = false;
  bool request_ = false;
  std::int64_t next_ = 0; // when it counts again
};

} // namespace vitrine::devices
