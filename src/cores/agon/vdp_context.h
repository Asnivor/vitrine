// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/context.h, video/buffers.h, video/agon_fonts.h, video/sprites.h

#pragma once

#include "cores/agon/vdp_canvas.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::agon {

// One piece of a buffer. Buffers can share a piece, so that a change through one shows in the other.
struct Block {
  std::vector<std::uint8_t> bytes;
  std::uint32_t written = 0; // where the packets go next, when they are sent into a buffer
  bool writable = false;     // made by the "create" command, the only ones that take packets
};
using BlockPtr = std::shared_ptr<Block>;
using Buffer = std::vector<BlockPtr>;

struct Font {
  std::uint8_t width = 8;
  std::uint8_t height = 8;
  std::uint8_t ascent = 7;
  std::uint8_t flags = 0;
  BlockPtr glyphs;
  BlockPtr offsets; // four bytes for each character, or none when they lie one after another

  static constexpr std::uint8_t kVariableWidth = 1;
};
using FontPtr = std::shared_ptr<Font>;

struct Bitmap {
  int width = 0;
  int height = 0;
  BitmapFormat format = BitmapFormat::Undefined;
  Colour foreground = 0x3F;
  BlockPtr pixels;

  [[nodiscard]] BitmapView view() const { return {width, height, format, foreground, pixels->bytes}; }
};

struct Sprite {
  int x = 0;
  int y = 0;
  std::vector<std::uint16_t> frames; // bitmaps
  std::uint8_t frame = 0;
  bool visible = false;
  bool hardware = false;
  PaintMode mode = PaintMode::Set;

  void sync_state(emu::StateArchive& ar);
};

// Which of the shared things a state refers to: each is written once, and referred to by its number.
class SharedState {
public:
  void block(emu::StateArchive& ar, BlockPtr& block);
  void font(emu::StateArchive& ar, FontPtr& font);

private:
  std::vector<BlockPtr> blocks_;
  std::vector<FontPtr> fonts_;
};

enum class PagedMode : std::uint8_t { Off, On, OffForNow, OnForNow };
enum class Pause : std::uint8_t { None, Frames, Page, ControlShift };
enum class View : std::uint8_t { Text, Whole, Graphics, Active };

// What the control characters draw with. A program can have several, and a stack of saved ones in each.
struct Context {
  // Text
  FontPtr font; // none is the system's own
  FontPtr text_font;
  FontPtr graphics_font;
  bool text_active = true; // the text cursor, or else the graphics one, says where characters go
  bool view_is_graphics = false;
  Point text_cursor;

  static constexpr std::uint8_t kScrollProtect = 0x01;
  static constexpr std::uint8_t kInvertHorizontal = 0x02;
  static constexpr std::uint8_t kInvertVertical = 0x04;
  static constexpr std::uint8_t kFlipXy = 0x08;
  static constexpr std::uint8_t kWrapY = 0x10;
  static constexpr std::uint8_t kHoldX = 0x20;
  static constexpr std::uint8_t kGraphicsNoSpecial = 0x40;
  std::uint8_t behaviour = 0;
  [[nodiscard]] bool has(std::uint8_t bit) const { return (behaviour & bit) != 0; }

  // The cursor's block
  bool cursor_enabled = true;
  bool cursor_flashing = true;
  bool cursor_hidden = false; // while characters are written
  std::uint16_t flash_ms = 640;
  std::uint32_t flashed_at = 0; // milliseconds
  std::uint8_t cursor_top = 0;
  std::uint8_t cursor_bottom = 255;
  std::uint8_t cursor_left = 0;
  std::uint8_t cursor_right = 255;
  struct Shape {
    int x = 0;
    int y = 0;
    int width = 0; // none when 0
    int height = 0;
    Colour colour = 0x3F; // what the picture is reversed with
    bool visible = true;
  } shape;

  // Pauses
  Pause pause = Pause::None;
  std::uint8_t wait_frames = 0;
  std::uint8_t idle_frames = 0;
  std::uint8_t control_pause_frames = 3;
  PagedMode paged = PagedMode::Off;
  std::int8_t page_rows_left = 0;
  std::uint8_t page_context = 6;

  Rect whole;
  Rect text_view;
  Rect graphics_view;

  // Paint. The colour numbers are the program's, the colours what they stood for.
  Canvas::PaintOptions graphics_paint;
  Canvas::PaintOptions graphics_back_paint;
  Canvas::PaintOptions text_paint;
  Colour graphics_colour = 0x3F;
  Colour graphics_back = 0;
  Colour text_colour = 0x3F;
  Colour text_back = 0;
  std::uint8_t graphics_number = 15;
  std::uint8_t graphics_back_number = 0;
  std::uint8_t text_number = 15;
  std::uint8_t text_back_number = 0;
  std::uint8_t line_thickness = 1;
  std::array<std::uint8_t, 8> pattern{0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
  std::uint8_t pattern_length = 8;
  std::uint16_t bitmap = 0xFA00;
  std::uint16_t transform = 0xFFFF;                                                // none
  std::vector<std::uint16_t> characters = std::vector<std::uint16_t>(256, 0xFFFF); // bitmaps in place of characters
  bool plotting_text = false; // the canvas is set up for characters

  // Points
  bool logical = true; // 1280 by 1024 upwards, or else the screen's own points downwards
  Point origin;
  Point program_origin; // as the program gave it
  Point p1;             // the last three, on the screen
  Point p2;
  Point p3;
  Point step;    // between the last two
  Point program; // the last, as the program gave it
  std::vector<Point> path;
  std::uint8_t last_plot = 0;

  void sync_state(emu::StateArchive& ar, SharedState& shared);
};

} // namespace vitrine::agon
