// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::gamemachine {

// The table-top machine's sound: a 555 timer whose five capacitors, and the voltage it compares with, hang on the
// processor's port 4.
//
//   bit 0     holds the timer still
//   bit 1     connects 470 uF to the control pin, which makes what bit 7 does a slide of about a second
//   bits 2-6  50 pF, 1 nF, 2 nF, 5 nF and 10 nF, beside 50 pF that are always there: more is lower
//   bit 7     pulls the control pin down, which is higher
//
// A capacitor that is let go keeps its charge. The circuit is Sean Riddle's tracing, as MAME's netlist has it
// (src/mame/vtech/nl_gamemachine.cpp, CC0-1.0, Couriersud); the sums are ours, in whole numbers so that every machine
// gets the same ones. Voltages are fractions of the 5 V supply, in 2^24ths.
class Voice {
public:
  static constexpr int kStepClocks = 4; // of 2.1 MHz

  void set_port(std::uint8_t value) {
    std::int64_t charge = std::int64_t{timing_} * kFixed;
    int total = kFixed;
    for (std::size_t index = 0; index < kCapacitors.size(); ++index) {
      const int bit = 4 << index;
      if ((value & bit) != 0) {
        charge += std::int64_t{(port_ & bit) != 0 ? timing_ : kept_[index]} * kCapacitors[index];
        total += kCapacitors[index];
      } else if ((port_ & bit) != 0) {
        kept_[index] = timing_;
      }
    }
    timing_ = static_cast<std::int32_t>(charge / total);
    rise_ = rate(5'121'348, total);
    fall_ = rate(8'322'000, total);
    port_ = value;
  }

  // The next four clocks. True while the timer's output is high, and the loudspeaker on.
  bool step() {
    const bool down = (port_ & 0x80) != 0;
    const std::int32_t rest = down ? kLowControl : kHighControl;
    std::int32_t control = rest;
    if ((port_ & 0x02) != 0) {
      slide_ += (((std::int64_t{rest} << 16) - slide_) * (down ? 16'522 : 9'270)) >> 32;
      control = static_cast<std::int32_t>(slide_ >> 16);
    }
    if ((port_ & 0x01) != 0) {
      timing_ -= part(timing_, fall_);
      high_ = false;
      return false;
    }
    const std::int32_t before = timing_;
    const std::int32_t change = high_ ? part(kSupply - before, rise_) : -part(before, fall_);
    const std::int32_t turn = high_ ? control : control / 2;
    timing_ = before + change;
    if (high_ ? timing_ >= turn : timing_ <= turn) {
      // what is left of the four clocks goes the other way
      constexpr std::int64_t kWhole = 256;
      const std::int64_t left =
          change == 0 ? 0 : kWhole - std::clamp<std::int64_t>((turn - before) * kWhole / change, 0, kWhole);
      high_ = !high_;
      const std::int32_t other = high_ ? part(kSupply - turn, rise_) : -part(turn, fall_);
      timing_ = turn + static_cast<std::int32_t>(other * left / kWhole);
    }
    return high_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("voice", 1, [&] {
      archive.sync("port", port_);
      archive.sync("high", high_);
      archive.sync("timing", timing_);
      archive.sync("slide", slide_);
      archive.sync_array("kept", std::span(kept_));
      archive.sync("rise", rise_);
      archive.sync("fall", fall_);
    });
  }

private:
  static constexpr std::int32_t kSupply = 1 << 24;
  static constexpr int kFixed = 50; // pF
  static constexpr std::array<int, 5> kCapacitors = {50, 1'000, 2'000, 5'000, 10'000};
  // The control pin, between the timer's own 5K and 10K with 4.3K beside the first, and with bit 7's 2.4K beside the
  // other.
  static constexpr std::int32_t kHighControl = 13'626'900; // 4.06 V
  static constexpr std::int32_t kLowControl = 7'645'500;   // 2.28 V

  static constexpr std::int32_t part(std::int32_t difference, int rate) {
    return static_cast<std::int32_t>((std::int64_t{difference} * rate) >> 20);
  }
  // What a step moves of a difference, in 2^20ths: `one` is that for 1 pF, through 390K up or 240K down.
  static constexpr int rate(int one, int capacitance) {
    const std::int64_t linear = one / capacitance;
    return static_cast<int>(linear - ((linear * linear) >> 21));
  }

  std::uint8_t port_ = 0;
  bool high_ = false;
  std::int32_t timing_ = 0;
  std::int64_t slide_ = 0; // the 470 uF, in 2^40ths
  std::array<std::int32_t, 5> kept_{};
  int rise_ = rate(5'121'348, kFixed);
  int fall_ = rate(8'322'000, kFixed);
};

} // namespace vitrine::cores::gamemachine
