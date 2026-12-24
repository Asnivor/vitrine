// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::boards {

// The AIM-65's thermal printer: ten heating elements on a bar that sweeps the paper, each over two characters' width,
// while the paper creeps up. One line of dots is ten steps of the bar, left and right in turn, and the printer tells
// the computer of each step by turning its strobe over; the computer heats the elements that have a dot there.
//
// Timed for the 120 lines a minute of the User's Guide: 90 steps for a line of text, and a moment to start.
class AimPrinter {
public:
  static constexpr int kColumns = 120; // twenty characters of five dots, with one between them
  static constexpr int kBytes = kColumns / 8;
  static constexpr int kPaperRows = 120; // what is kept to be seen
  using Row = std::array<std::uint8_t, kBytes>;

  // The motor, from the 6522's CB2, and the elements, a set bit for each that is on: every cycle of the 1 MHz clock.
  void tick(bool motor, unsigned elements) {
    if (motor != motor_) {
      motor_ = motor;
      if (motor) {
        wait_ = kStartCycles;
        step_ = -1;
        rows_.fill(Row{});
      } else {
        finish_line();
      }
      start_ = true;
      strobe_ = false;
    }
    if (!motor_) {
      return;
    }
    if (step_ >= 0 && step_ < kSteps) {
      burn(elements);
    }
    if (--wait_ > 0) {
      return;
    }
    wait_ = kStepCycles;
    if (start_) {
      start_ = false; // the bar has reached its first position
      return;
    }
    strobe_ = !strobe_;
    ++step_;
  }

  // The signal that says a line begins (it falls), and the one that turns over at each step.
  [[nodiscard]] bool start() const { return start_; }
  [[nodiscard]] bool strobe() const { return strobe_; }

  // The rows finished since the last call of begin_frame(), and the last ones on the paper, the newest at the bottom.
  void begin_frame() { printed_.clear(); }
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  [[nodiscard]] std::span<const std::uint8_t> paper() const { return paper_; }

  void clear() { *this = AimPrinter{}; }
  void sync_state(emu::StateArchive& archive) {
    archive.section("printer", 1, [&] {
      archive.sync("motor", motor_);
      archive.sync("start", start_);
      archive.sync("strobe", strobe_);
      archive.sync("wait", wait_);
      archive.sync("step", step_);
      for (Row& row : rows_) {
        archive.sync_array("row", std::span(row));
      }
      archive.sync_array("paper", std::span(paper_));
    });
  }

private:
  static constexpr int kStartCycles = 25'000;
  static constexpr int kStepCycles = 5'000;
  static constexpr int kElements = 10;
  static constexpr int kPositions = 10; // of an element: the five columns of its right-hand character, then the left's
  static constexpr int kDotRows = 10;
  static constexpr int kSteps = kDotRows * kPositions;

  void burn(unsigned elements) {
    if (elements == 0) {
      return;
    }
    const int row = step_ / kPositions;
    const int position = row % 2 == 0 ? step_ % kPositions : kPositions - 1 - step_ % kPositions;
    constexpr int kCharacter = 5;
    constexpr int kPitch = 2 * (kCharacter + 1); // from one element to the next
    const int across = position + (position >= kCharacter ? 1 : 0);
    for (int element = 0; element < kElements; ++element) {
      if (((elements >> element) & 1) != 0) {
        const int column = kColumns - 1 - (element * kPitch + across + 1);
        rows_[static_cast<std::size_t>(row)][static_cast<std::size_t>(column / 8)] |=
            static_cast<std::uint8_t>(0x80 >> (column % 8));
      }
    }
  }
  void finish_line() {
    if (step_ < 0) {
      return;
    }
    for (const Row& row : rows_) {
      printed_.insert(printed_.end(), row.begin(), row.end());
      std::copy(paper_.begin() + kBytes, paper_.end(), paper_.begin());
      std::copy(row.begin(), row.end(), paper_.end() - kBytes);
    }
    step_ = -1;
  }

  bool motor_ = false;
  bool start_ = true;
  bool strobe_ = false;
  int wait_ = 0;
  int step_ = -1;
  std::array<Row, kDotRows> rows_{};
  std::vector<std::uint8_t> printed_; // output, not state
  std::array<std::uint8_t, static_cast<std::size_t>(kPaperRows* kBytes)> paper_{};
};

} // namespace vitrine::cores::boards
