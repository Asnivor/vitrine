// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/ppu/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/video/snes_ppu/snes_beam.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Super Nintendo's two picture chips, the S-PPU1 (5C77) and the S-PPU2 (5C78): up to four layers of characters or
// one that is turned and scaled, 128 objects, two windows, and a screen that is added to another. Dot by dot, with
// every layer's fetches where they are in the line.
//
// Time is in clocks of the crystal, two at a time.
class SnesPpu {
public:
  static constexpr int kDots = 512; // half ones
  static constexpr int kRows = 239;
  static constexpr int kShortRows = 224;
  static constexpr std::size_t kVideoWords = 0x8000;
  static constexpr std::size_t kColors = 256;
  static constexpr std::size_t kObjectBytes = 544;

  // A picture, or two woven fields.
  struct Picture {
    const std::uint32_t* pixels;
    int width; // 256, unless a row has half dots
    int height;
    bool woven;
  };

  explicit SnesPpu(bool pal);

  void power_on();
  void reset();
  void run(int clocks);

  // The registers, by their address' lower six bits. `open` is what the bus still has; `latched` is the level of the
  // line that can hold the beam's place.
  [[nodiscard]] std::uint8_t read(unsigned number, std::uint8_t open, bool latched);
  void write(unsigned number, std::uint8_t value);
  void latch_place();

  // The first line after the picture.
  [[nodiscard]] int end_line() const { return overscan_ ? 240 : 225; }
  [[nodiscard]] bool interlaced() const { return shown_interlaced_; }
  [[nodiscard]] const SnesBeam& beam() const { return beam_; }

  // In colours for the screen.
  [[nodiscard]] Picture picture();

  [[nodiscard]] std::span<std::uint16_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint16_t> colors() { return colors_; }
  [[nodiscard]] std::span<std::uint8_t> objects() { return objects_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kLayers = 4;
  static constexpr std::size_t kObjectLayer = 4; // after the four, for windows and sums
  static constexpr std::size_t kColorWindow = 5;
  static constexpr std::size_t kBackLayer = 5; // for sums
  static constexpr int kFirstDot = 56;         // of a line, in clocks
  static constexpr int kLastFind = 1016;       // of an object
  static constexpr int kLastLayerFetch = 1052;
  static constexpr int kFirstFetch = 1080; // of the next line's objects
  static constexpr int kShortEnd = 225;    // the first line after a picture without overscan
  static constexpr int kMostTiles = 34;
  static constexpr int kMostObjects = 32;
  static constexpr unsigned kDotBits = 15;               // the brightness is above them
  static constexpr std::uint8_t kFirstAddedObject = 192; // the upper four of the objects' palettes

  enum class Depth : std::uint8_t { Two, Four, Eight, Turned, None };
  // The main screen, and the one that is added to it.
  enum Screen : std::uint8_t { kMain, kSub };

  struct Pixel {
    std::uint8_t priority = 0; // 0: nothing there
    std::uint8_t color = 0;
    std::uint8_t group = 0;
  };
  struct Tile {
    std::uint16_t address = 0;
    std::uint8_t color = 0;
    std::uint8_t group = 0;
    std::uint8_t priority = 0;
    bool mirrored = false;
    std::uint64_t dots = 0; // a byte for each, the left one lowest
  };
  struct Layer {
    // set by the registers
    std::uint8_t size = 0;
    std::uint16_t map = 0;
    std::uint16_t characters = 0;
    bool large = false;
    std::array<bool, 2> shown{}; // by Screen
    std::uint16_t across = 0;
    std::uint16_t down = 0;
    bool mosaic = false;
    // by the mode
    Depth depth = Depth::None;
    std::array<std::uint8_t, 2> priorities{};
    // of the line
    std::uint16_t mosaic_left = 0;
    std::uint16_t mosaic_dot = 0;
    Pixel mosaic_pixel;
    std::uint16_t offset_across = 0; // the third layer's, for the first two
    std::uint16_t offset_down = 0;
    std::uint8_t at = 0;
    std::uint8_t dot = 0;
    std::array<Tile, 66> tiles{};
    std::array<Pixel, 2> out{};
  };
  struct ObjectTile {
    std::uint16_t x = 0;
    std::uint8_t priority = 0;
    std::uint8_t color = 0;
    bool mirrored = false;
    std::uint32_t data = 0;
  };
  struct ObjectLine {
    std::int32_t objects = 0; // found, one more than there can be at most
    std::int32_t tiles = 0;
    std::array<std::uint8_t, kMostObjects> found{};
    std::array<ObjectTile, kMostTiles> fetched{};
  };
  struct Object {
    int x;
    int y;
    int width;
    int height;
    unsigned character;
    unsigned attributes;
  };
  struct Window {
    std::array<bool, 2> enabled{};
    std::array<bool, 2> inverted{};
    std::uint8_t logic = 0;
    std::array<bool, 2> hides{}; // by Screen
  };

  // The turned layer's place in its map at a line's dot 0, in 1/256 of a dot, and its step.
  struct TurnedLine {
    int x;
    int y;
    int step_x;
    int step_y;
  };
  // Of a stretch of a line that is drawn in one go, with room for eight dots at a time.
  using RowBytes = std::array<std::uint8_t, 256 + 8>;
  struct Row {
    RowBytes priority;
    RowBytes color;
  };
  struct Front {
    RowBytes color;
    RowBytes layer;
  };
  struct Rows {
    std::array<Row, kLayers> layers;
    Row objects;
    Front main;
    Front sub;
  };

  // ---- the line's course ----
  void prepare();
  [[nodiscard]] int clocks_together(int most) const;
  void run_together(int clocks);
  [[nodiscard]] int idle_clocks(int most) const;
  void cycle();
  void begin_line();
  void run_dot(bool half, int x);
  void fetch_layers(int step, int clock);
  void begin_dots();

  // ---- the layers ----
  [[nodiscard]] bool half_dots() const { return mode_ == 5 || mode_ == 6; }
  [[nodiscard]] bool any_mosaic() const;
  [[nodiscard]] int mosaic_row() const { return mosaic_size_ - mosaic_line_; }
  void step_mosaic();
  void fetch_name(std::size_t index, int clock);
  void fetch_offset(int row, int clock);
  void fetch_characters(std::size_t index, unsigned plane, int clock, bool second);
  void run_layer(std::size_t index, Screen screen, int x);
  void run_turned(std::size_t index);
  [[nodiscard]] TurnedLine turned_line() const;
  [[nodiscard]] Pixel turned_pixel(std::size_t index, const TurnedLine& line, int x) const;

  // ---- many dots in one go ----
  void draw_row(int x, int count);
  static void make_row(Layer& layer, int x, int count, int size, Row& row);
  void make_turned_row(std::size_t index, int count, Row& row);
  void find_fronts(Screen screen, int begin, int end, bool one, bool two, Front& front) const;
  void add_rows(int begin, int end, bool one, bool two, std::uint32_t* dots);

  // ---- the objects ----
  [[nodiscard]] Object object(unsigned index) const;
  void reset_object_address();
  void set_first_object();
  void begin_object_line();
  void find_object(unsigned index);
  void fetch_objects();
  void draw_objects();

  // ---- windows, sums ----
  void run_windows(int x);
  [[nodiscard]] static bool in_window(const Window& window, bool one, bool two);
  [[nodiscard]] std::array<bool, 2> colors_on(bool one, bool two) const;
  void add_screens(int x);
  [[nodiscard]] bool shows_nothing() const { return blank_ || (!overscan_ && beam_.line() >= kShortEnd); }
  [[nodiscard]] std::uint16_t fixed_color() const {
    return static_cast<std::uint16_t>(fixed_[0] | fixed_[1] << 5 | fixed_[2] << 10);
  }
  [[nodiscard]] std::size_t front(Screen screen, Pixel& pixel) const;
  [[nodiscard]] std::uint16_t sub_dot(bool half);
  [[nodiscard]] std::uint16_t main_dot();
  [[nodiscard]] std::uint16_t color_of(std::size_t layer, const Pixel& pixel);
  [[nodiscard]] std::uint16_t color(std::uint8_t index);
  [[nodiscard]] std::uint16_t blend(std::uint16_t first, std::uint16_t second) const;

  // ---- the registers ----
  void set_mode();
  [[nodiscard]] bool drawing() const { return !blank_ && beam_.line() < end_line(); }
  [[nodiscard]] bool showing_colors() const;
  [[nodiscard]] std::uint16_t video_address() const;
  [[nodiscard]] std::uint16_t read_video() const;
  void write_video(bool upper, std::uint8_t value);
  [[nodiscard]] std::size_t object_address(unsigned address) const;
  void write_object(std::uint8_t value);
  void write_across(std::size_t layer, std::uint8_t value);
  void write_down(std::size_t layer, std::uint8_t value);
  void write_turned(std::uint16_t& value, std::uint8_t byte);
  void set_window_select(std::size_t first, std::uint8_t value);
  [[nodiscard]] std::uint32_t product() const;

  const bool pal_;
  SnesBeam beam_;

  std::array<std::uint16_t, kVideoWords> memory_{};
  std::array<std::uint16_t, kColors> colors_{};
  std::array<std::uint8_t, kObjectBytes> objects_{};

  std::array<Layer, kLayers> layers_{};
  std::array<ObjectLine, 2> object_lines_{};
  // The objects of the line that is being shown: made from what was fetched, not kept in a state.
  std::array<Pixel, 256> object_dots_{};
  bool objects_there_ = false;
  std::array<Pixel, 2> object_out_{};
  // What the registers say, found again before each run and not kept in a state.
  std::size_t used_layers_ = 0;
  bool uses_windows_ = false;
  Rows rows_{};

  // ---- the registers ----
  std::uint8_t brightness_ = 0;
  bool blank_ = true;
  std::uint8_t mode_ = 0;
  bool third_first_ = false; // mode 1's third layer before all
  std::uint8_t mosaic_size_ = 1;
  std::uint8_t mosaic_line_ = 0;
  std::uint16_t video_address_ = 0;
  std::uint8_t video_step_ = 1;
  std::uint8_t video_mapping_ = 0;
  bool video_step_high_ = false;
  std::uint16_t video_latch_ = 0;
  std::uint8_t color_address_ = 0;
  bool color_second_ = false;
  std::uint8_t color_latch_ = 0;
  std::uint8_t color_shown_ = 0; // the last that the picture asked for

  std::uint16_t object_base_ = 0;
  std::uint16_t object_address_ = 0;
  bool object_rotation_ = false;
  std::uint8_t object_latch_ = 0;
  std::uint8_t object_shown_ = 0; // that the picture deals with
  std::uint8_t object_size_ = 0;
  std::uint8_t object_gap_ = 0;
  std::uint16_t object_characters_ = 0;
  bool object_interlaced_ = false;
  std::array<bool, 2> object_on_{};
  std::array<std::uint8_t, 4> object_priorities_{};
  std::uint8_t first_object_ = 0;
  bool too_many_objects_ = false;
  bool too_many_tiles_ = false;
  // of the line
  std::uint8_t line_first_object_ = 0;
  std::uint8_t object_line_ = 0;  // which of the two is being found
  std::int32_t fetch_object_ = 0; // which of those found is fetched
  std::int32_t fetch_column_ = 0;
  bool fetch_second_ = false;
  std::int32_t fetch_clock_ = 0;

  std::uint8_t scroll_latch1_ = 0;
  std::uint8_t scroll_latch2_ = 0;
  std::uint8_t turned_latch_ = 0;
  std::uint16_t turned_across_ = 0;
  std::uint16_t turned_down_ = 0;
  std::uint16_t turned_a_ = 0;
  std::uint16_t turned_b_ = 0;
  std::uint16_t turned_c_ = 0;
  std::uint16_t turned_d_ = 0;
  std::uint16_t turned_x_ = 0;
  std::uint16_t turned_y_ = 0;
  bool turned_mirrored_ = false;
  bool turned_upside_down_ = false;
  std::uint8_t turned_outside_ = 0;

  std::array<Window, 6> windows_{}; // the last one's `hides` aren't used
  std::array<std::uint8_t, 2> window_left_{};
  std::array<std::uint8_t, 2> window_right_{};
  std::array<bool, 2> window_begun_{};
  std::array<bool, 2> window_ended_{};
  std::array<std::uint8_t, 2> color_mask_{}; // by Screen
  std::array<bool, 2> color_on_{};           // by Screen, at this dot

  bool direct_colors_ = false;
  bool add_sub_ = false; // the other screen, and not the fixed colour
  std::array<bool, 6> added_{};
  bool halved_ = false;
  bool subtracted_ = false;
  std::array<std::uint8_t, 3> fixed_{};
  // of the dot
  std::array<std::uint16_t, 2> dot_color_{};
  std::array<bool, 2> dot_on_{};
  bool sub_empty_ = false;
  bool dot_adds_sub_ = false;
  bool dot_halved_ = false;

  bool interlace_ = false;
  bool overscan_ = false;
  bool pseudo_half_dots_ = false;
  bool extra_layer_ = false;
  bool shown_interlaced_ = false; // as this picture began
  bool shown_overscan_ = false;

  std::uint16_t held_dot_ = 0;
  std::uint16_t held_line_ = 0;
  bool held_ = false;
  bool held_dot_second_ = false;
  bool held_line_second_ = false;
  std::uint8_t bus1_ = 0xFF; // what each chip last gave
  std::uint8_t bus2_ = 0xFF;

  // The picture: brightness and colour, of both fields, and which rows have half dots.
  std::vector<std::uint32_t> dots_;
  std::array<std::uint8_t, std::size_t{2} * kRows> wide_{};
  std::vector<std::uint32_t> pixels_;
};

} // namespace vitrine::devices
