// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/luxor/abc80x_v.cpp, abc80x.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/saa5050/saa5050.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::abc800 {

enum class Model : std::uint8_t { Abc800C, Abc800M, Abc802, Abc806 };

// The pictures of the ABC 800 family: characters from 2K of memory, 80 or 40 in each of 24 rows, and on all but the
// ABC 802 dots from the high resolution memory under and over them.
//
// - ABC 800 C: a teletext generator with Swedish letters, 40 columns; 256 by 240 dots in four of eight colours.
// - ABC 800 M: a 6845 and one colour, 80 columns; the same dots.
// - ABC 802:   a 6845 and one colour, 80 or 40 columns, with attributes among the characters.
// - ABC 806:   a 6845, 80 or 40 columns with a colour attribute each; 512 by 240 dots in sixteen of eight colours.
//
// It is drawn a character cell at a time up to the beam (run_to), before anything it shows changes.
class Video {
public:
  static constexpr int kCellsPerLine = 128;
  static constexpr int kCellDots = 6;                          // at 12 MHz
  static constexpr int kCyclesPerLine = kCellsPerLine * 3 / 2; // of the 3 MHz processor
  static constexpr int kWidth = 624;
  static constexpr int kLines = 288; // of the picture; the ABC 800 C's has two rows of dots in each

  static constexpr std::size_t kCharacterMemory = 0x800;
  static constexpr std::size_t kDotMemory = 0x4000; // the ABC 800's; the ABC 806 has more

  struct Roms {
    std::vector<std::uint8_t> characters;
    std::vector<std::uint8_t> dot_colours; // HRU II: what a pair of bits stands for in each of 128 selections
    std::vector<std::uint8_t> rows;        // ABC 806, RAD: which row of a character a line shows
    std::vector<std::uint8_t> dot_lines;   // ABC 806, V50: which lines have dots
  };

  // `dots` is the high resolution memory: 16K, or all of the ABC 806's.
  Video(Model model, Roms roms, std::span<const std::uint8_t> dots);

  [[nodiscard]] static int frame_lines(Model model) { return model == Model::Abc800C ? 313 : 314; }

  void power_on();
  // Draws up to `cycle` of the processor's clock.
  void run_to(std::int64_t cycle);

  // ---- the memories and registers the processor sees; call run_to first ----
  [[nodiscard]] std::span<std::uint8_t> characters() { return character_memory_; }
  [[nodiscard]] std::span<const std::uint8_t> characters() const { return character_memory_; }
  [[nodiscard]] std::span<std::uint8_t> attributes() { return attribute_memory_; }
  void select_register(std::uint8_t value) { crtc_.write_index(value); }
  void write_register(std::uint8_t value) { crtc_.write_data(value); }
  [[nodiscard]] std::uint8_t read_register() { return static_cast<std::uint8_t>(crtc_.read_data()); }
  void set_dot_offset(std::uint8_t value) { dot_offset_ = value; } // the lines the dots start late, or their page
  void set_dot_selection(std::uint8_t value) { dot_selection_ = value; }
  void set_dot_colour(int index, std::uint8_t value) { dot_colours_[static_cast<std::size_t>(index & 15)] = value; }
  void set_columns_80(bool on) { columns_80_ = on; }
  void set_text_off(bool off) { text_off_ = off; }
  void set_sync_delay(int lines) { sync_delay_ = lines; }
  [[nodiscard]] bool vertical_sync() const { return model_ == Model::Abc806 ? delayed_sync_ : raw_sync(); }

  // ---- the picture ----
  void set_colour(std::uint32_t colour); // of the one-colour models
  void show();                           // makes the newest whole picture the one pixels() gives
  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int height() const { return kLines * rows_per_line_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Listener {
    void crtc_hsync_on() {}
    void crtc_hsync_off() {}
    void crtc_vsync_on() {}
    void crtc_vsync_off() {}
    void crtc_hsync_final_character() {}
    int crtc_split_address(int /*row*/, int /*line*/) { return -1; }
    [[nodiscard]] bool crtc_has_split() const { return false; }
  };

  // What a cell's place in the frame says, from the 6845 or, on the ABC 800 C, its own counters.
  struct Signals {
    int address = 0;
    int row = 0;
    bool display = false;
    bool cursor = false;
    bool horizontal_sync = false;
  };

  static constexpr int kMargin = 16 * kCellDots; // of the line's buffer, past the visible part

  [[nodiscard]] Signals signals() const;
  void next_cell();
  [[nodiscard]] bool raw_sync() const;
  void start_line();
  void end_line();
  void end_picture();
  void delay_sync();
  void put(std::uint8_t dots, std::uint8_t ink, std::uint8_t paper, int delay);
  void draw_teletext(const Signals& now);
  void draw_800m(const Signals& now);
  void draw_802(const Signals& now);
  void draw_806(const Signals& now);
  void read_attribute_806(int address);
  void add_dots_800();
  void add_dots_806();
  void add_dot(int x, std::uint8_t colour, bool over);
  void show_line();

  Model model_;
  Roms roms_;
  std::span<const std::uint8_t> dots_;
  std::array<std::uint8_t, kCharacterMemory> character_memory_{};
  std::array<std::uint8_t, kCharacterMemory> attribute_memory_{};
  Listener listener_;
  devices::Crtc6845<Listener> crtc_{devices::Crtc6845<Listener>::Type::Type2, listener_};
  devices::Saa5050 teletext_;
  int rows_per_line_;

  std::array<std::vector<std::uint8_t>, 2> pictures_; // colour numbers: the newest whole one and the next
  std::vector<std::uint32_t> pixels_;
  std::size_t shown_ = 0;
  std::uint32_t colour_ = 0xFFFFFFFFU;
  // a line's colours, one row or two
  std::array<std::array<std::uint8_t, kWidth + kMargin>, 2> line_{};

  // registers
  std::uint8_t dot_offset_ = 0;
  std::uint8_t dot_selection_ = 0;
  std::array<std::uint8_t, 16> dot_colours_{};
  bool columns_80_ = true;
  bool text_off_ = false;
  int sync_delay_ = 0;

  // the beam
  std::int64_t cells_done_ = 0;
  int own_cell_ = 0; // the ABC 800 C's counters
  int own_line_ = 0;
  bool was_horizontal_sync_ = false;
  bool was_vertical_sync_ = false;
  bool picture_ended_ = false; // the vertical sync has begun
  int beam_cell_ = 0;          // from the start of the visible part of the line
  int beam_line_ = 0;
  bool line_displayed_ = false; // some of it was in the display
  int display_line_ = 0;        // lines displayed since the vertical sync
  int dot_row_ = 0;             // the ABC 806's lines of dots

  // the row of characters being drawn
  std::uint8_t ink_ = 7;
  std::uint8_t paper_ = 0;
  bool underline_ = false;
  bool flash_ = false;
  bool clear_ = false;
  bool graphics_ = false;
  int size_ = 0;             // the ABC 806's E5 and E6: 0 normal, 1 and 2 the halves of a tall one, 3 wide
  bool second_half_ = false; // of a wide character
  std::uint8_t wide_dots_ = 0;
  std::uint8_t wide_ink_ = 0;
  std::uint8_t wide_paper_ = 0;

  std::uint8_t cursors_ = 0; // the ABC 800 C's last characters that have the cursor, the newest in bit 0
  bool flash_clock_ = false;
  int flash_fields_ = 0;
  std::uint64_t sync_history_ = 0; // the vertical sync at each line, the newest in bit 0
  bool delayed_sync_ = false;
  int dot_line_ = 0; // lines since the delayed sync ended
};

} // namespace vitrine::cores::abc800
