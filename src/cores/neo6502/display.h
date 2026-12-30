// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592
//               core/firmware/common/sources/interface/{console,graphics,gfxcommands,efla,ellipse,
// logo,sprites,sprites_xor,tilemap,turtle,cursor,mouse}.cpp

#pragma once

#include "cores/neo6502/memory.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::neo6502 {

// The control codes that the console, the keyboard and the editor share.
enum Control : std::uint8_t {
  kLeft = 1,
  kRight = 4,
  kInsert = 5,
  kPageDown = 6,
  kEnd = 7,
  kBackspace = 8,
  kTab = 9,
  kLineFeed = 10,
  kClear = 12,
  kEnter = 13,
  kInsertLine = 16,
  kDeleteLine = 17,
  kPageUp = 18,
  kDown = 19,
  kHome = 20,
  kVerticalTab = 22,
  kUp = 23,
  kReverse = 24,
  kDelete = 26,
  kEscape = 27,
};

// The picture and all that the firmware draws in it: the console's text, shapes, tiles, sprites, the turtle and the
// mouse pointer.
class Display {
public:
  static constexpr int kColumns = 53;
  static constexpr int kRows = 30;

  explicit Display(Memory& memory) : memory_(memory) {}

  // As at the start: the palette, a clear console, no sprites, the logo.
  void reset();
  void sync_state(emu::StateArchive& s);

  // --- the console
  void write(int code);
  void print(std::string_view text);
  [[nodiscard]] std::uint8_t define_character(int parameters);
  [[nodiscard]] std::uint8_t set_cursor(int x, int y);
  [[nodiscard]] int cursor_x() const { return cursor_x_; }
  [[nodiscard]] int cursor_y() const { return cursor_y_; }
  void read_line(int address); // the line that the cursor is on, into memory
  void insert_line(int y);
  void delete_line(int y);
  void clear_screen();
  void clear_area(int x1, int y1, int x2, int y2);
  void set_text_colours(int foreground, int background);
  [[nodiscard]] int foreground() const { return foreground_; }
  [[nodiscard]] int background() const { return background_; }
  void reverse_cursor();
  void show_cursor(bool shown) { cursor_shown_ = shown; }

  // --- shapes, by the API's own numbers
  struct Paint {
    std::uint8_t keep = 0; // bits of the picture that stay
    std::uint8_t flip = 7; // then exclusive-ored with this
    std::uint8_t solid = 0;
    std::uint8_t size = 1;
    std::uint8_t mirror = 0;
  };
  Paint& paint() { return paint_; }
  void line(int x1, int y1, int x2, int y2);
  void rectangle(int x1, int y1, int x2, int y2, bool solid, bool black = false);
  void ellipse(int x1, int y1, int x2, int y2);
  void plot(int x, int y);
  void text(int x, int y, std::string_view text);
  void image(int x, int y, int id);
  void set_tilemap(int address, int x, int y);
  [[nodiscard]] std::uint8_t draw_tilemap(int x1, int y1, int x2, int y2);
  [[nodiscard]] static bool on_screen(int x, int y) { return x >= 0 && y >= 0 && x < kWidth && y < kHeight; }

  // --- the palette
  void set_palette(int colour, std::uint8_t r, std::uint8_t g, std::uint8_t b);
  void default_palette();
  [[nodiscard]] std::span<const std::uint8_t, 3> palette(int colour) const {
    return std::span<const std::uint8_t, 3>(&palette_[static_cast<std::size_t>(colour & 0xFF) * 3], 3);
  }

  // --- sprites
  [[nodiscard]] bool sprites_in_use() const { return sprites_drawn_ > 0; }
  void reset_sprites();
  [[nodiscard]] std::uint8_t update_sprite(std::span<const std::uint8_t, 8> parameters);
  void hide_sprite(int id);
  [[nodiscard]] std::uint8_t sprite_position(int parameters);
  [[nodiscard]] bool sprites_touch(int a, int b, int distance, std::uint8_t& error) const;

  // --- the turtle
  void start_turtle(std::uint8_t sprite);
  void turn_turtle(int degrees);
  void move_turtle(int distance, std::uint8_t colour, bool draw);
  void home_turtle();
  void show_turtle(bool shown);

  // --- the mouse pointer
  [[nodiscard]] bool set_pointer(int id); // false where there is no such pointer
  struct Pointer {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    bool shown = false;
  };
  Pointer& pointer() { return pointer_; }

  void latch_pointer(); // at the end of a frame: where the next one shows it
  // One line as the picture's hardware shows it.
  void show_line(int y, std::span<std::uint32_t, kWidth> out) const;

private:
  static constexpr int kStride = 80; // the console's memory holds longer lines than are shown

  struct Sprite {
    bool drawn = false;
    bool visible = false;
    std::int16_t x = -1; // the corner
    std::int16_t y = -1;
    std::int16_t centre_x = -1;
    std::int16_t centre_y = -1;
    std::int16_t size = 0;
    std::uint8_t image = 0xFF;
    std::int32_t address = 0; // in the object memory; -1: the turtle's picture
    std::uint8_t mirror = 0;
    std::uint8_t anchor = 0;
  };

  static constexpr std::int32_t kTurtlePicture = -1;

  void mix_colour(int colour);
  void paint_cell(int x, int y);
  void draw_cell(int x, int y, int code);
  void copy_cell(int from_x, int from_y, int to_x, int to_y);
  [[nodiscard]] int line_end(int y) const;
  void delete_character();
  void insert_character();
  void mix(int offset, int keep);
  void plot_unchecked(int x, int y);
  void symmetry(int xs, int ys, int x, int y);
  [[nodiscard]] int find_image(int type, int id) const;
  void draw_logo();
  void draw_sprite(const Sprite& sprite);
  void unpack_turtle(int angle);
  void update_turtle();
  void draw_tile_row(int& at, int tile, int row, int count, int size);
  void draw_tile_end(int& at, int tile, int row, int count, int size);
  void put_tile_pixel(int& at, int colour);

  Memory& memory_;
  std::array<std::uint16_t, static_cast<std::size_t>(kStride) * (kRows + 1)> cells_{};
  std::array<std::uint8_t, kRows> continues_{}; // the line goes on in the next
  std::array<std::uint8_t, 64 * 8> user_font_{};
  std::uint8_t cursor_x_ = 0;
  std::uint8_t cursor_y_ = 0;
  std::uint8_t foreground_ = 7;
  std::uint8_t background_ = 0;
  bool cursor_shown_ = true;
  Paint paint_;
  std::array<std::uint8_t, 256 * 3> palette_{};
  std::int32_t map_ = -1; // the tilemap's address
  std::int16_t map_width_ = 0;
  std::int16_t map_height_ = 0;
  std::int16_t map_x_ = 0;
  std::int16_t map_y_ = 0;
  std::array<Sprite, 128> sprites_{};
  std::int16_t sprites_drawn_ = 0;
  std::int16_t turtle_sprite_ = -1; // the sprite whose picture is turned
  std::int16_t turtle_angle_ = 0;
  std::int16_t turtle_colour_ = 7;
  std::array<std::uint8_t, 128> turtle_picture_{};
  bool turtle_shown_ = false;
  std::uint8_t turtle_id_ = 0;
  std::int32_t turtle_turn_ = 0;
  double turtle_x_ = 0;
  double turtle_y_ = 0;
  Pointer pointer_;
  std::uint8_t pointer_id_ = 0;
  std::int16_t shown_left_ = -1; // the pointer in this frame's picture; -1: none
  std::int16_t shown_top_ = 0;
  std::uint8_t shown_id_ = 0;
  std::array<std::uint32_t, 256> colours_{}; // the palette as the board shows it
};

} // namespace vitrine::neo6502
