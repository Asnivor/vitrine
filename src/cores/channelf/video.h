// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::channelf {

// How a console's counters run. A line has 128 places of a dot, 104 of them seen.
struct Timing {
  int clock_hz;    // the processor's
  int line_clocks; // processor clocks in a line
  int row_lines;   // lines to a row of dots
  int first_row;   // the row counter where a frame starts
  int frame_lines;
};

// The Channel F's picture: 128 by 64 dots of two bits, which the processor can write, one at a time, but not read. Two
// dots at the end of each row, 125 and 126, choose the row's background. The memory is busy with the picture, so a dot
// that has been asked for is written at the next line's sync pulse, with whatever the ports hold at that time.
//
// Made after Fairchild's schematics of the FVE100 (1977) and Luxor's of its PAL version (1978).
class Video {
public:
  static constexpr int kColumns = 128;
  static constexpr int kRows = 64;
  // What the blanking leaves of a line is dots 6 to 109. A set hides the first and last rows.
  static constexpr int kFirstColumn = 6;
  static constexpr int kWidth = 104;
  static constexpr int kFirstRow = 4;
  static constexpr int kShownRows = 58;

  explicit Video(const Timing& timing);

  void power_on();
  // Runs up to `now`, in processor clocks since power on.
  void run_to(std::int64_t now);

  // The ports, as the program writes them: the dot's column and row are inverted.
  void set_colour(std::uint8_t port1) { colour_ = port1; }
  void set_column(std::uint8_t port4) { column_ = port4; }
  void set_row(std::uint8_t port5) { row_ = port5; }
  // The write line. While it is up a new write is armed; the write follows after it falls.
  void set_write(bool up);

  // The row counter's bits, from which the console makes its tones.
  [[nodiscard]] int row_counter() const;
  [[nodiscard]] std::int64_t lines() const { return line_count_; }
  // When the counter moves on next.
  [[nodiscard]] std::int64_t next_line() const { return line_start_ + timing_.line_clocks; }

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int height() const { return kShownRows * timing_.row_lines; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Write : std::uint8_t { Done, Armed, Waiting };

  [[nodiscard]] int row_of(int line) const { return timing_.first_row + line / timing_.row_lines; }
  void write_dot();
  void draw_line();

  const Timing timing_;
  // where in the line the sync pulse begins and ends
  const int sync_start_;
  const int sync_end_;

  std::array<std::uint8_t, static_cast<std::size_t>(kColumns) * kRows> memory_{};
  std::vector<std::uint32_t> pixels_;
  std::int64_t line_start_ = 0;
  std::int64_t line_count_ = 0;
  std::int64_t now_ = 0;
  int line_ = 0;
  std::uint8_t colour_ = 0;
  std::uint8_t column_ = 0;
  std::uint8_t row_ = 0;
  Write write_ = Write::Done;
};

} // namespace vitrine::cores::channelf
