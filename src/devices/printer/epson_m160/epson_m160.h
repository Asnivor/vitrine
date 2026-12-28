// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/machine/epson_m160.cpp and epson_m160.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Epson's Model 160 printer, the mechanism in pocket-sized machines: four solenoids on a carriage that a cam moves over
// 36 dots each, so that one turn of the cam prints a line of 144 dots and feeds the paper by one. The machine times its
// dots by two detectors: one that changes 252 times in a line, and one that gives a pulse at its end.
class EpsonM160 {
public:
  static constexpr int kHeads = 4;
  static constexpr int kDotsPerHead = 36;
  static constexpr int kDots = kHeads * kDotsPerHead;
  static constexpr std::size_t kRowBytes = kDots / 8;

  explicit EpsonM160(int clock_hz);

  void power_on();
  void advance(int cycles);

  void set_motor(bool on);
  void set_brake(bool on);
  // The solenoids, the one for the leftmost dots in bit 0.
  void set_heads(std::uint8_t heads);

  [[nodiscard]] bool timing() const { return timing_; }
  [[nodiscard]] bool line_end() const { return line_end_; }

  // The rows of dots finished since clear_rows(), kRowBytes each with the leftmost dot in the high bit. Output only: not
  // part of the state.
  [[nodiscard]] std::span<const std::uint8_t> rows() const { return rows_; }
  void clear_rows() { rows_.clear(); }

  void sync_state(emu::StateArchive& archive);

private:
  void run_motor();
  void step();
  void feed();

  std::int64_t step_period_; // in cycles, times a million
  std::int64_t end_delay_;
  std::int64_t end_width_;
  std::int64_t to_step_ = 0;
  std::int64_t to_end_ = 0; // to the next change of the line's end, or 0
  bool motor_ = false;
  bool brake_ = false;
  bool running_ = false;
  bool timing_ = false;
  bool line_end_ = false;
  std::uint8_t heads_ = 0;
  int step_ = 0;
  std::array<std::uint8_t, kRowBytes> row_{};
  std::vector<std::uint8_t> rows_;
};

} // namespace vitrine::devices
