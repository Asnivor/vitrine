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

// The Micro-Professor's printer, the PRT-MPF: a Seikosha MTP201A. A head of seven heating elements, one above the
// other, is swept across the paper by a motor and brought back by the same motor, which moves the paper meanwhile. The
// computer turns the motor on and off, sees a pulse for each column of dots from a generator on its shaft, and a switch
// that says the head is at home.
//
// About 0.8 lines a second, says the PRT-MPF's manual, and pulses of about 4 ms. With 4.0 ms the MPF-IP's program,
// which heats a dot for 3.1 ms and then looks for the pulse's edges, would miss one in each character; 4.4 ms gives the
// manual's 20 characters of seven columns.
class MtpPrinter {
public:
  static constexpr int kColumns = 144;
  static constexpr int kBytes = kColumns / 8;
  static constexpr int kPaperRows = 500; // what is kept to be seen
  static constexpr int kDotRows = 7;
  using Row = std::array<std::uint8_t, kBytes>;

  explicit MtpPrinter(int clock_hz) : pulse_cycles_(clock_hz / 10'000 * kPulseTenths) {}

  // Port CA: bit 7 the motor, bits 6 to 0 the elements from the top.
  void write(std::uint8_t value) { port_ = value; }
  // Port CB: bit 0 the generator's pulse, bit 1 the switch, high while the head is at home.
  [[nodiscard]] std::uint8_t read() const {
    return static_cast<std::uint8_t>((phase_ >= pulse_cycles_ / 2 ? 1 : 0) | (position_ < kHomePulses ? 2 : 0));
  }
  void tick() {
    if ((port_ & kMotor) == 0) {
      return;
    }
    const int column = position_ - kFirstColumn;
    if ((port_ & kElements) != 0 && column >= 0 && column < kColumns) {
      burn(column);
    }
    if (++phase_ < pulse_cycles_) {
      return;
    }
    phase_ = 0;
    heat_.fill(0);
    if (++position_ == kForwardPulses) {
      finish_line();
    } else if (position_ == kRoundPulses) {
      position_ = 0;
    }
  }

  // The rows finished since the last call of begin_frame(), and the last ones on the paper, the newest at the bottom.
  void begin_frame() { printed_.clear(); }
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  [[nodiscard]] std::span<const std::uint8_t> paper() const { return paper_; }

  void clear() {
    port_ = 0;
    phase_ = 0;
    position_ = 0;
    rows_ = {};
    heat_.fill(0);
    std::fill(paper_.begin(), paper_.end(), std::uint8_t{0});
  }
  void sync_state(emu::StateArchive& archive) {
    archive.section("printer", 1, [&] {
      archive.sync("port", port_);
      archive.sync("phase", phase_);
      archive.sync("position", position_);
      archive.sync_array("heat", std::span(heat_));
      for (Row& row : rows_) {
        archive.sync_array("row", std::span(row));
      }
      archive.sync_array("paper", std::span(paper_));
    });
  }

private:
  static constexpr int kPulseTenths = 44; // of a millisecond
  static constexpr std::uint8_t kMotor = 0x80;
  static constexpr std::uint8_t kElements = 0x7F;
  // Where the head is, counted in pulses: at home, over the paper, and on its way back.
  static constexpr int kHomePulses = 8; // "more than 8 cycles"
  static constexpr int kFirstColumn = 12;
  static constexpr int kForwardPulses = kFirstColumn + kColumns;
  static constexpr int kRoundPulses = 284;
  static constexpr int kGapRows = 7; // 1.8 mm between lines of characters 1.7 mm high

  // An element marks the paper once it has been hot for a quarter of a column's time. The board's program leaves the
  // elements on a little into the next column now and then.
  void burn(int column) {
    for (std::size_t row = 0; row < kDotRows; ++row) {
      if (((port_ >> (kDotRows - 1 - row)) & 1) != 0 && ++heat_[row] == pulse_cycles_ / 4) {
        rows_[row][static_cast<std::size_t>(column / 8)] |= static_cast<std::uint8_t>(0x80 >> (column % 8));
      }
    }
  }
  void finish_line() {
    for (const Row& row : rows_) {
      add_row(row);
    }
    for (int gap = 0; gap < kGapRows; ++gap) {
      add_row(Row{});
    }
    rows_ = {};
  }
  void add_row(const Row& row) {
    printed_.insert(printed_.end(), row.begin(), row.end());
    std::copy(paper_.begin() + kBytes, paper_.end(), paper_.begin());
    std::copy(row.begin(), row.end(), paper_.end() - kBytes);
  }

  int pulse_cycles_;
  std::uint8_t port_ = 0;
  int phase_ = 0;
  int position_ = 0;
  std::array<Row, kDotRows> rows_{};
  std::array<int, kDotRows> heat_{};  // cycles that each element has been on, in this column
  std::vector<std::uint8_t> printed_; // output, not state
  std::array<std::uint8_t, static_cast<std::size_t>(kPaperRows* kBytes)> paper_{};
};

} // namespace vitrine::cores::boards
