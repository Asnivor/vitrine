// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Dan Boris, hap
// Derived from: MAME @ db241df3f0 src/mame/entex/advision.cpp (the lights' times)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The mirror as a part of its own, which
// notes the lights' changes when they happen.

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::advision {

// The column of forty lights and the mirror that spreads it over the window. The mirror has two sides, and turns at a
// speed of its own: the program waits for each half turn and then has 60 microseconds for every column.
//
// Times are the processor's clock, 11 MHz.
class Mirror {
public:
  static constexpr int kMicrosecond = 11;
  static constexpr int kStepClocks = 20 * kMicrosecond; // a third of a column: programs may draw in other widths
  static constexpr std::size_t kSteps = 480;            // that the window shows
  static constexpr std::size_t kLatches = 5;            // of eight lights
  static constexpr int kLight = 4;                      // lines to a light, of which the first stays dark
  static constexpr int kWidth = static_cast<int>(kSteps);
  static constexpr int kHeight = static_cast<int>(kLatches) * 8 * kLight;

  void power_on() {
    latches_.fill(0);
    outputs_.fill(0);
    steps_.fill(0);
    lit_ = strobe_ = false;
    select_ = 0;
    off_at_ = kNever;
    next_step_ = kSteps;
    draw();
  }

  // A half turn begins.
  void start_turn(std::int64_t now) {
    show_until(now);
    steps_.fill(0);
    start_ = now;
    next_step_ = 0;
  }
  // The pulse at its start, which the program sees.
  [[nodiscard]] bool pulse(std::int64_t now) const {
    constexpr int kPulse = 100 * kMicrosecond;
    return now - start_ < kPulse;
  }

  // Port 2: which latch the next byte goes to, and the strobe that puts all of them on the lights.
  void control(std::uint8_t lines, std::int64_t now) {
    select_ = static_cast<std::uint8_t>(lines >> 5);
    if (select_ == 0 && off_at_ == kNever) {
      constexpr int kOffDelay = 39 * kMicrosecond;
      off_at_ = now + kOffDelay;
    }
    const bool strobe = (lines & 0x10) != 0;
    if (strobe && !strobe_) {
      show_until(now);
      outputs_ = latches_;
      lit_ = true;
      off_at_ = kNever;
    }
    strobe_ = strobe;
  }
  // A byte that the processor reads from the memory.
  void data(std::uint8_t value) {
    if (select_ > 0 && select_ <= kLatches) {
      latches_[kLatches - select_] = static_cast<std::uint8_t>(~value);
    }
  }
  [[nodiscard]] std::uint8_t select() const { return select_; }

  // The time goes on to `now`.
  void show_until(std::int64_t now) {
    if (off_at_ != kNever && off_at_ <= now) {
      fill_steps(off_at_);
      lit_ = false;
      off_at_ = kNever;
    }
    fill_steps(now);
  }

  void draw() {
    constexpr std::uint32_t kDark = 0xFF000000;
    constexpr std::uint32_t kRed = 0xFFFF1015;
    for (int y = 0; y < kHeight; ++y) {
      const int light = y / kLight;
      const auto latch = static_cast<std::size_t>(light / 8);
      const int bit = 7 - light % 8;
      const auto row = std::span(pixels_).subspan(static_cast<std::size_t>(y) * kSteps, kSteps);
      for (std::size_t step = 0; step < kSteps; ++step) {
        row[step] = y % kLight != 0 && (steps_[step * kLatches + latch] >> bit & 1) != 0 ? kRed : kDark;
      }
    }
  }
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("mirror", 1, [&] {
      archive.sync_array("latches", std::span(latches_));
      archive.sync_array("outputs", std::span(outputs_));
      archive.sync_array("steps", std::span(steps_));
      archive.sync("lit", lit_);
      archive.sync("strobe", strobe_);
      archive.sync("select", select_);
      archive.sync("start", start_);
      archive.sync("off_at", off_at_);
      archive.sync("next_step", next_step_);
      next_step_ = std::min<std::uint32_t>(next_step_, kSteps);
    });
  }

private:
  static constexpr std::int64_t kNever = -1;

  void fill_steps(std::int64_t now) {
    while (next_step_ < kSteps && start_ + std::int64_t{next_step_} * kStepClocks < now) {
      if (lit_) {
        std::ranges::copy(outputs_, steps_.begin() + static_cast<std::ptrdiff_t>(next_step_ * kLatches));
      }
      ++next_step_;
    }
  }

  std::array<std::uint8_t, kLatches> latches_{};
  std::array<std::uint8_t, kLatches> outputs_{};
  std::array<std::uint8_t, kSteps * kLatches> steps_{}; // what was lit in this half turn
  bool lit_ = false;
  bool strobe_ = false;
  std::uint8_t select_ = 0;
  std::int64_t start_ = 0;       // of the half turn
  std::int64_t off_at_ = kNever; // when the lights go out
  std::uint32_t next_step_ = kSteps;
  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(kSteps * static_cast<std::size_t>(kHeight));
};

} // namespace vitrine::cores::advision
