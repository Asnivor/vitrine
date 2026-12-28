// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic, Karl-Ludwig Deisenhofer
// Derived from: MAME @ db241df3f0
//               src/mame/dec/vtvideo.cpp (the attributes' brightness, the row of the underline and the stretched
// dot) Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::rainbow {

// The text display: Digital's DC011, which times it, and DC012, which shows the characters, as in the VT100. Each row
// of characters ends with the place of the next one, so that rows move without being copied; with it goes whether the
// row is of double size, and whether it is in the region that scrolls smoothly.
class Video {
public:
  static constexpr std::size_t kMemoryBytes = 0x2000; // 4K of characters, then 4K of attributes
  static constexpr int kLineClocks = 306;             // of the 8088: 1530 dots of 24.0734 MHz

  // `characters`: the character generator's ROM, 16 bytes for each.
  explicit Video(std::span<const std::uint8_t> characters);

  void reset();
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::uint8_t read(std::uint32_t at) const { return memory_[at]; }
  void write(std::uint32_t at, std::uint8_t value) { memory_[at] = value; }

  void write_timing(std::uint8_t value);  // the DC011
  void write_control(std::uint8_t value); // the DC012
  void show(bool on) { shown_ = on; }

  void run_to(std::int64_t clock);
  // When it next fetches a row or ends a field.
  [[nodiscard]] std::int64_t next_event() const { return line_start_ + kLineClocks; }
  // How long the 8088 waits for the memory now: a row's fetch takes a line.
  [[nodiscard]] int wait(std::int64_t clock) const {
    return fetching_ && clock < line_start_ + kLineClocks ? static_cast<int>(line_start_ + kLineClocks - clock) : 0;
  }
  // The vertical interrupt, until the program clears it.
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  // A field has ended since this was last called.
  bool take_field();
  [[nodiscard]] std::int64_t line_start() const { return line_start_; }

  void set_colour(int red, int green, int blue);
  [[nodiscard]] emu::VideoView view() const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kAttributes = 0x1000;
  static constexpr int kColumns = 132;
  static constexpr int kWidth = kColumns * 9;
  static constexpr int kFieldRows = 240;
  static constexpr int kRowScans = 10;

  struct Row {
    std::array<std::uint8_t, kColumns> characters{};
    std::array<std::uint8_t, kColumns> attributes{};
    int length = 0;
    std::uint16_t next = 0;
    std::uint8_t line = 0; // the attributes of the whole
    std::uint8_t next_line = 0;
  };

  void draw_line();
  void draw_row(std::uint32_t* out, int scan) const;
  void next_row();
  void fetch(std::uint16_t address, std::uint8_t line);
  void start_field();
  [[nodiscard]] int columns() const { return wide_ ? kColumns : 80; }
  [[nodiscard]] int cell() const { return wide_ ? 9 : 10; }
  [[nodiscard]] bool forty_eight() const { return dense_ && interlaced_; }
  [[nodiscard]] int blank_lines() const { return fifty_hertz_ ? 50 : 20; } // of the field's, before the first shown

  std::span<const std::uint8_t> characters_;
  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 4> colours_{};

  bool wide_ = false; // 132 columns
  bool fifty_hertz_ = false;
  bool interlaced_ = true;
  bool dense_ = false; // 48 rows
  bool shown_ = false;
  bool reversed_ = false;
  bool blink_ = false;
  int latch_low_ = 0;
  int latch_ = 0;  // how far the scrolling region has moved, once the next field starts
  int scroll_ = 0; // now

  std::int64_t line_start_ = 0;
  int line_ = 0;
  int lines_ = 262; // in this field
  bool odd_field_ = false;
  bool field_done_ = false;
  bool interrupt_ = false;
  bool fetching_ = false;
  Row row_;
  int count_ = 0; // of scan rows, which doesn't scroll
  bool started_ = false;
};

} // namespace vitrine::cores::rainbow
