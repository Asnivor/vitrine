// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Miodrag Milanovic, Carl, Brian Johnson
// Derived from: MAME @ db241df3f0 src/devices/video/upd7220.cpp (the figures' steps and the parameters' layout)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// NEC's uPD7220 graphics display controller: a 16-byte FIFO, a display address generator and a figure drawer that makes
// one read-modify-write cycle a dot (NEC, uPD7220/7220A User's Manual, 1985).
//
// Time is the chip's own 2xWCLK clock. A figure is drawn a dot at a time as run_to() advances, and the FIFO waits
// behind it. The board owns the raster: it asks for each line's address as it draws it, and says when each line begins,
// so that a chip set to draw only during blanking does.
//
// Memory is the board's display memory, in 16-bit words:
//   std::uint16_t gdc_read(std::uint32_t address);
//   void gdc_modify(std::uint32_t address, std::uint16_t data, std::uint16_t mask, int operation);
// where `data` has only bits that `mask` lets through, and `operation` is one of Operation.
template <class Memory>
class Upd7220 {
public:
  enum Operation { kReplace, kComplement, kReset, kSet };
  // Status register bits.
  static constexpr int kDataReady = 0x01;
  static constexpr int kFifoFull = 0x02;
  static constexpr int kFifoEmpty = 0x04;
  static constexpr int kDrawing = 0x08;
  static constexpr int kVerticalSync = 0x20;
  static constexpr int kHorizontalBlank = 0x40;
  // A read-modify-write cycle's length.
  static constexpr int kDrawClocks = 4;

  // The SYNC parameters, in words and lines.
  struct Timing {
    int mode = 0x10;
    int active_words = 80;
    int horizontal_sync = 8;
    int horizontal_front = 10;
    int horizontal_back = 8;
    int vertical_sync = 8;
    int vertical_front = 7;
    int vertical_back = 25;
    int active_lines = 400;

    [[nodiscard]] int words_per_line() const {
      return active_words + horizontal_sync + horizontal_front + horizontal_back;
    }
    [[nodiscard]] int lines_per_field() const { return active_lines + vertical_sync + vertical_front + vertical_back; }
  };

  // Where a display line begins, and its place in its row of lines_per_row().
  struct Line {
    std::uint32_t address = 0;
    int raster = 0;
    bool image = false; // the partition's IM bit: the address advances every second display cycle
  };

  struct Cursor {
    std::uint32_t address = 0;
    int top = 0;
    int bottom = 0;
    int blink_rate = 0;
    bool displayed = false;
    bool blinks = false;
  };

  explicit Upd7220(Memory& memory) : memory_(memory) {}

  // The uPD72020's display has two partitions.
  bool two_partitions = false;
  // How long it takes over each command and parameter; a program that sends them quickly can then fill the FIFO.
  int entry_clocks = 0;

  void reset();
  void run_to(std::int64_t clock);
  // A raster line begins now; `blank` when it is one of the vertical blank's.
  void begin_line(std::int64_t clock, bool blank) {
    run_to(clock);
    line_clock_ = clock;
    vertical_blank_ = blank;
  }

  void write_parameter(std::uint8_t value) { push(value); }
  void write_command(std::uint8_t value) { push(static_cast<std::uint16_t>(kCommandFlag | value)); }
  // Without the two sync bits, which are the board's to add.
  [[nodiscard]] std::uint8_t status() const;
  std::uint8_t read_data();

  // One of the display's partitions, as latched for this field.
  struct Partition {
    std::uint32_t address = 0;
    int lines = 0;
    bool image = false;
  };
  [[nodiscard]] Partition partition(int index) const;

  // The display address generator: once a field, then once a line.
  void begin_field();
  Line next_line();

  [[nodiscard]] const Timing& timing() const { return timing_; }
  [[nodiscard]] bool display_enabled() const { return display_enabled_; }
  [[nodiscard]] bool master() const { return master_; }
  [[nodiscard]] int pitch() const { return pitch_; }
  [[nodiscard]] int partitions() const { return two_partitions ? 2 : 4; }
  [[nodiscard]] int lines_per_row() const { return lines_per_row_; }
  [[nodiscard]] int display_zoom() const { return display_zoom_; }
  [[nodiscard]] Cursor cursor() const {
    return {address_, cursor_top_, cursor_bottom_, blink_rate_, cursor_displayed_, !steady_cursor_};
  }
  [[nodiscard]] bool drawing() const { return figure_ != Figure::None; }
  // Changes whenever RESET or SYNC sets the timing.
  [[nodiscard]] std::uint32_t timing_changes() const { return timing_changes_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kFifoSize = 16;
  static constexpr std::uint16_t kCommandFlag = 0x100;
  static constexpr std::uint32_t kAddressMask = 0x3FFFF;

  enum class Figure : std::uint8_t { None, Words, Dots, Line, Arc, Rectangle, Characters };

  void push(std::uint16_t entry);
  void process(std::uint16_t entry);
  void command(std::uint8_t value);
  void parameter(std::uint8_t value);
  void set_timing();
  void set_partition(int index);
  void reset_figure_parameters();
  void begin_words();
  void read_words();
  void queue_read(int value);
  void begin_figure(Figure figure);
  void draw_step();
  void finish_figure();
  void character_step();
  void plot(int cycle);
  void move(int direction);
  void turn_character_row();
  [[nodiscard]] std::int64_t drawing_time(std::int64_t clock) const;
  [[nodiscard]] bool graphics_mode() const { return (timing_.mode & 0x22) == 0x02; }
  [[nodiscard]] bool dot_mode() const { return graphics_mode() || ((timing_.mode & 0x22) == 0 && graphics_drawing_); }
  // The pitch for the word transfers, whose addresses step by a whole one in graphics mode.
  [[nodiscard]] int word_pitch() const { return graphics_mode() ? pitch_ : pitch_ >> (graphics_drawing_ ? 1 : 0); }
  [[nodiscard]] int dot_pitch() const { return pitch_ >> (dot_mode() && graphics_drawing_ ? 1 : 0); }
  static int sign_extend(int value) { return (value & 0x2000) != 0 ? (value & 0x3FFF) - 0x4000 : value & 0x3FFF; }

  Memory& memory_;
  Timing timing_;
  std::uint32_t timing_changes_ = 0;

  std::int64_t clock_ = 0;
  std::int64_t line_clock_ = 0;
  bool vertical_blank_ = false;

  std::array<std::uint16_t, kFifoSize> fifo_{};
  int fifo_head_ = 0;
  int fifo_count_ = 0;
  bool reading_ = false;

  std::uint8_t command_ = 0;
  int parameter_count_ = 0;
  std::array<std::uint8_t, 16> parameters_{};
  std::array<std::uint8_t, 16> parameter_ram_{};
  int parameter_ram_at_ = 0;

  bool display_enabled_ = false;
  bool master_ = false;
  int pitch_ = 80;
  int lines_per_row_ = 1;
  int display_zoom_ = 0;
  int character_zoom_ = 0;
  bool cursor_displayed_ = false;
  bool steady_cursor_ = false;
  int blink_rate_ = 0;
  int cursor_top_ = 0;
  int cursor_bottom_ = 0;

  // The display's place.
  std::array<std::uint8_t, 16> partitions_{};
  int partition_ = 0;
  int partition_lines_ = 0;
  std::uint32_t row_address_ = 0;
  int raster_ = 0;
  bool image_ = false;

  // Drawing.
  std::uint32_t address_ = 0;
  std::uint16_t mask_ = 0;
  std::uint16_t pattern_ = 0;
  int operation_ = 0;
  int direction_ = 0;
  int figure_type_ = 0;
  bool graphics_drawing_ = false;
  int dc_ = 0;
  int d_ = 8;
  int d1_ = -1;
  int d2_ = 8;
  int dm_ = -1;

  Figure figure_ = Figure::None;
  std::uint16_t word_mask_ = 0;
  int step_ = 0;
  int error_ = 0;
  int radius_ = 0;
  int octant_ = 0;
  int side_ = 0;
  int side_step_ = 0;
  int row_repeat_ = 0;
  int column_ = 0;
  int column_repeat_ = 0;
  bool returning_ = false;
};

} // namespace vitrine::devices

#include "devices/video/upd7220/upd7220_impl.h"
