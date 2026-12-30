// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0
//               src/mame/nec/pc88va_v.cpp (the registers, the screen tables and the processors' commands)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/pc88va/clock.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::pc88va {

// The picture: the uPD72022 (NEC's Intelligent Display Processor) with its text and sprites out of the 64 KB of text
// memory, two graphics screens of up to four strips out of the graphics memory, the palettes, and the priorities that
// put it all together. A line is drawn as it begins. Time is master ticks.
class Video {
public:
  static constexpr int kWidth = 640;
  static constexpr int kMaxHeight = 480;
  static constexpr std::size_t kTextBytes = 0x10000;

  // `text`: the text memory. `font`: the character ROM, kanji first and the 8-dot characters at 40000.
  // `user_characters`: the 16 KB that are RAM.
  Video(std::span<std::uint8_t> text, std::span<const std::uint8_t> graphics, std::span<const std::uint8_t> font,
        std::span<const std::uint8_t> user_characters);

  // `high_scan`: the monitor's 24.8 kHz, until the program says what it wants.
  void reset(std::int64_t time, bool high_scan);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_line_; }
  // The start of the vertical sync, once.
  bool take_retrace();
  [[nodiscard]] bool blanked() const { return line_ >= shown_lines_; }
  [[nodiscard]] std::uint32_t fields() const { return fields_; }

  // Ports 100 to 13F, 148, 200 to 27F and 300 to 33F.
  static bool has_port(int port);
  [[nodiscard]] std::uint8_t read_port(int port) const;
  void write_port(int port, std::uint8_t value);
  // Ports 142 and 146.
  [[nodiscard]] std::uint8_t status() const { return blanked() ? 0x40 : 0x00; }
  void command(std::uint8_t value);
  void parameter(std::uint8_t value);
  // Ports 14C to 14F: a character's dots for the program.
  [[nodiscard]] std::uint8_t read_character() const;
  void select_character(int port, std::uint8_t value);

  [[nodiscard]] const std::uint32_t* pixels() const { return pixels_.data(); }
  [[nodiscard]] int height() const { return height_; }
  // In hundredths of a hertz, and the lines to a field.
  [[nodiscard]] std::int64_t line_rate() const { return kTicksPerSecond * 100 / line_ticks_; }
  [[nodiscard]] int lines_per_field() const { return lines_; }

  void sync_state(emu::StateArchive& archive);

private:
  using Line = std::array<std::uint32_t, kWidth>; // 0 where nothing is drawn

  // What the four palette choices are for, and the four layers of the lower priorities.
  enum Layer { kText, kSprites, kGraphics0, kGraphics1 };

  // One of the graphics' four strips, as ports 200 to 27F give it.
  struct Strip {
    std::uint32_t start = 0; // FSA
    int width = 0;           // FBW, in bytes
    int lines = 0;           // FBL
    int dots = 0;            // the fine horizontal scroll
    int across = 0;          // OFX, in bytes
    int down = 0;            // OFY
    std::uint32_t shown = 0; // DSA
    int height = 0;          // DSH
    int top = 0;             // DSP
  };

  // What a text cell looks like.
  struct Look {
    int ink = 0;
    int paper = 0;
    bool reversed = false;
    bool hidden = false;
    bool blinks = false;
    bool middle_line = false;
    bool under_line = false;
  };

  [[nodiscard]] int word(int port) const;
  [[nodiscard]] int text_word(std::uint32_t address) const;
  void set_colour(int number);
  void apply_sync();
  void start_field();
  void run_command();
  void switch_sprite(int address, bool on);

  [[nodiscard]] int palette_bank(Layer layer) const;
  void draw_line(int y);
  void draw_layer(int layer, int y, Line& line) const;
  void draw_text(int y, Line& line) const;
  void draw_sprites(int y, Line& line) const;
  void draw_graphics(int screen, int y, Line& line) const;
  [[nodiscard]] Strip strip(int number, bool fixed) const;
  void draw_strip(const Strip& strip, int screen, int y, bool fixed, bool five_bits, Line& line) const;
  void draw_planes(const Strip& strip, int screen, int y, bool fixed, Line& line) const;
  [[nodiscard]] Look look(int mode, int colours, int attribute) const;
  [[nodiscard]] int glyph_line(int code, int raster) const;
  [[nodiscard]] static std::uint32_t kanji_address(int first, int second);

  std::span<std::uint8_t> text_;
  std::span<const std::uint8_t> graphics_;
  std::span<const std::uint8_t> font_;
  std::span<const std::uint8_t> user_characters_;

  std::array<std::uint8_t, 0x40> registers_{};      // ports 100 to 13F
  std::array<std::uint8_t, 0x80> strip_registers_{}; // ports 200 to 27F
  std::array<std::uint8_t, 0x40> palette_{};        // ports 300 to 33F
  std::array<std::uint32_t, 33> colours_{};         // the palette's 32, and the backdrop
  std::uint8_t text_control_ = 0;                   // port 148

  // The display processor.
  int command_ = 0;
  int parameter_count_ = 0;
  std::array<std::uint8_t, 16> parameters_{};
  std::array<std::uint8_t, 14> sync_{};
  bool display_on_ = false;
  bool sprites_on_ = false;
  bool sprites_doubled_ = false;
  int table_ = 0;          // the text's screen tables
  int attributes_ = 0;     // from a character to its attribute
  int row_height_ = 16;
  int middle_line_ = 0;
  int blink_ = 0x100;
  int sprite_table_ = 0;
  int cursor_ = 0;         // the sprite that is the cursor, as its place in the table
  bool cursor_blinks_ = false;
  bool sprite_address_next_ = false;
  std::uint8_t sprite_address_ = 0;

  std::array<std::uint8_t, 3> character_{}; // its code's two bytes, and the line with the half

  // The beam.
  std::int64_t next_line_ = 0;
  std::int64_t line_ticks_ = 1;
  int line_ = 0;
  int lines_ = 440;
  int shown_lines_ = 400;
  int retrace_line_ = 407;
  int height_ = 400;
  bool interlaced_ = false;
  bool text_doubled_ = false;
  bool retrace_ = false;
  std::uint32_t fields_ = 0;

  std::vector<std::uint32_t> pixels_ = std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kMaxHeight);
};

} // namespace vitrine::cores::pc88va
