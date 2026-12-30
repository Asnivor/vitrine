// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/adc.cpp, GPL-3.0

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The NEC uPD7002: a four-channel analogue-to-digital converter (the BBC Micro's joystick port), 8-bit
// conversions in 4 ms and 10-bit in 10 ms. Writing register 0 starts a conversion of the channel it
// names; end of conversion lowers EOC (the BBC's system VIA CB1). The machine sets each channel's
// level (0-1023; 1023 is the joystick's left or up, as the BBC's pots run).
class Upd7002 {
public:
  Upd7002() { reset(); }

  void reset() {
    status_ = 0xC0;  // not busy, no conversion ended
    analogue_ = 0;
    digital_ = 0;
    timer_ = 0;
  }

  void write(int reg, std::uint8_t value) {
    if ((reg & 3) != 0) {
      return;
    }
    status_ = static_cast<std::uint8_t>((value & 0x0F) | 0x80);  // busy, EOC high
    status_ = static_cast<std::uint8_t>(status_ | (((digital_ >> 14) & 3) << 4));
    timer_ = (value & 0x08) != 0 ? 10000 : 4000;
    analogue_ = channels[static_cast<std::size_t>(value & 3)];
  }
  std::uint8_t read(int reg) {
    switch (reg & 3) {
    case 0: return status_;
    case 1:
      status_ |= 0x80;  // reading the result clears EOC
      return static_cast<std::uint8_t>(digital_ >> 8);
    default: return static_cast<std::uint8_t>(digital_);
    }
  }
  [[nodiscard]] std::uint8_t peek(int reg) const {
    return (reg & 3) == 0 ? status_ : (reg & 3) == 1 ? static_cast<std::uint8_t>(digital_ >> 8) : static_cast<std::uint8_t>(digital_);
  }

  // One microsecond. Returns EOC (low: a conversion has ended).
  bool tick() {
    if (timer_ > 0 && --timer_ == 0) {
      digital_ = static_cast<std::uint16_t>(analogue_ << 6);
      status_ = static_cast<std::uint8_t>((status_ & 0x0F) | (((digital_ >> 14) & 3) << 4) | 0x40);  // not busy, EOC low
    }
    return (status_ & 0x80) != 0;
  }

  std::array<std::uint16_t, 4> channels{1023 / 2 + 1, 1023 / 2 + 1, 1023 / 2 + 1, 1023 / 2 + 1};

  void sync_state(emu::StateArchive& ar) {
    ar.section("uPD7002", 1, [&] {
      ar.sync("status", status_);
      ar.sync("analogue", analogue_);
      ar.sync("digital", digital_);
      ar.sync("timer", timer_);
    });
  }

private:
  std::uint8_t status_ = 0;
  std::uint16_t analogue_ = 0, digital_ = 0;
  int timer_ = 0;
};

} // namespace vitrine::devices
