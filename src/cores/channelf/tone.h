// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <cstdint>

namespace vitrine::cores::channelf {

// The console's one voice: three tones, made of the picture's row counter.
//
// In the first consoles a capacitor feeds the loudspeaker's transistor. It charges while the tone is on, so each note
// dies away within some 20 ms, and it is emptied when the tone is switched off. The later ones sound as long as the
// program wants.
class Tone {
public:
  static constexpr int kFull = 30'000;

  explicit Tone(bool dies_away) : dies_away_(dies_away) {}

  void power_on() {
    choice_ = 0;
    voltage_ = kStart;
  }

  // The top two bits of port 5, and the row counter, from `now` on (in processor clocks).
  void set_choice(std::uint8_t port5, std::int64_t now) {
    settle(now);
    choice_ = static_cast<std::uint8_t>(port5 >> 6);
  }
  void set_counter(int rows, std::int64_t now) {
    settle(now);
    rows_ = static_cast<std::uint8_t>(rows);
  }

  // The loudspeaker's level, 0 to kFull.
  [[nodiscard]] int level() const {
    if (!high()) {
      return 0;
    }
    return dies_away_ ? static_cast<int>(std::max<std::int64_t>(voltage_ - kBaseDrop, 0)) : kFull;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("tone", 1, [&] {
      archive.sync("choice", choice_);
      archive.sync("rows", rows_);
      archive.sync("voltage", voltage_);
      archive.sync("time", time_);
    });
  }

private:
  // The transistor's base, in tenths of a millivolt: 12 V through 820 and 910 ohms against 2.2K and the loudspeaker as
  // the base sees it, about 1.2K. The transistor stops at 0.7 V.
  static constexpr std::int64_t kStart = 37'000;
  static constexpr std::int64_t kBaseDrop = 7'000;
  // 4.7 uF through those, in processor clocks: 11.8 ms while the tone is high, 8.1 ms while a diode holds it low.
  static constexpr std::int64_t kHighTime = 21'100;
  static constexpr std::int64_t kLowTime = 14'500;
  static constexpr std::int64_t kRefillTime = 250; // a transistor straight across it

  // 1 the counter's bit 1, 2 its bit 2, 3 its bit 3 for as long as bit 5 is set.
  [[nodiscard]] bool high() const {
    switch (choice_) {
    case 1:
      return (rows_ & 0x02) != 0;
    case 2:
      return (rows_ & 0x04) != 0;
    case 3:
      return (rows_ & 0x28) == 0x28;
    default:
      return false;
    }
  }

  void settle(std::int64_t now) {
    const std::int64_t passed = std::max<std::int64_t>(now - time_, 0);
    time_ = now;
    if (choice_ == 0) {
      voltage_ = std::min(voltage_ + kStart * std::min(passed, kRefillTime) / kRefillTime, kStart);
    } else {
      const std::int64_t constant = high() ? kHighTime : kLowTime;
      voltage_ -= voltage_ * std::min(passed, constant) / constant;
    }
  }

  const bool dies_away_;
  std::uint8_t choice_ = 0;
  std::uint8_t rows_ = 0;
  std::int64_t voltage_ = kStart;
  std::int64_t time_ = 0;
};

} // namespace vitrine::cores::channelf
