// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/boards/drawing.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::boards {

// How bright each segment of a display looks. The boards light one digit at a time, over and over: a segment looks as
// bright as the share of the time it is lit, and goes on glowing for the eye for a frame or two.
//
// The machine says what is lit whenever that changes: show() with the digits chosen (a set bit each) and the segments
// driven. light() does it for a digit that is lit on its own, and lamps are segments like the others.
class LightMeter {
public:
  static constexpr std::size_t kSegments = 16;

  // A segment lit for one part in `share` of the time looks fully bright: about the number of digits that the machine
  // lights in turn.
  LightMeter(std::size_t digits, int share);

  void show(std::int64_t now, std::uint32_t digits, std::uint32_t segments) {
    if (digits == chosen_ && segments == driven_) {
      return;
    }
    collect(now);
    chosen_ = digits;
    driven_ = segments;
  }
  // A digit that has a memory of its own and stays lit without the machine: the segments it shows from now on. A digit
  // is either shown so or by show().
  void hold(std::size_t digit, std::uint32_t segments) { held_[digit] = segments; }
  // The end of a frame that `cycles` long: the levels are worked out from what was lit in it.
  void end_frame(std::int64_t now, int cycles);
  void clear();

  [[nodiscard]] std::uint8_t level(std::size_t digit, std::size_t segment) const { return levels_[digit][segment]; }
  // The segments of a digit that can be seen, a set bit each.
  [[nodiscard]] std::uint32_t visible(std::size_t digit) const;

  void sync_state(emu::StateArchive& archive, const char* name);

private:
  void collect(std::int64_t now);

  int share_;
  std::vector<std::array<std::uint32_t, kSegments>> lit_; // cycles, in this frame
  std::vector<std::array<std::uint8_t, kSegments>> levels_;
  std::vector<std::uint32_t> held_;
  std::uint32_t chosen_ = 0;
  std::uint32_t driven_ = 0;
  std::int64_t since_ = 0;
};

// The picture of a single-board computer: the board, drawn once, with displays, lamps, keys and switches that show what
// the machine is doing. The machine says where they are and how they look; a key can be pressed where it is drawn.
class BoardPanel {
public:
  enum class Shape {
    Seven,    // bits 0 to 6 are segments a to g, bit 7 the point
    Sixteen,  // the DL1416's: see build_sixteen() in panel.cpp
    Fourteen, // a to f, the middle's halves, the upright's, the slopes and the point: see build_fourteen()
  };
  struct Digit {
    Point centre;
    double height = 40;
    Colour colour{255, 48, 30};
    Shape shape = Shape::Seven;
  };
  struct Lamp {
    Point centre;
    double radius = 7;
    Colour colour{255, 40, 28};
  };
  struct Key {
    enum class Kind {
      Push,
      Slide, // a switch: `down` is its right-hand (or upper) position
    };
    std::string control; // the controller's button
    double x = 0, y = 0, width = 0, height = 0;
    std::string label;
    Colour cap{236, 236, 230};
    Colour ink{24, 24, 26};
    double label_height = 0; // 0: chosen by the key's size
    std::string second;      // a smaller legend below the first
    Kind kind = Kind::Push;
  };

  // A picture of dots within the picture: a strip of paper, or a television beside the board.
  struct Raster {
    int x = 0;
    int y = 0;
    int columns = 0; // a multiple of 8
    int rows = 0;
    int scale_x = 1;
    int scale_y = 1;
    Colour ink{40, 44, 120};
    Colour paper{232, 230, 218};
  };

  BoardPanel(int width, int height, const Colour& board) : base_(width, height, board), pressed_(base_) {}

  // The board, to draw on before finish().
  [[nodiscard]] Drawing& board() { return base_; }
  std::size_t add_digit(const Digit& digit);
  std::size_t add_lamp(const Lamp& lamp);
  std::size_t add_key(Key key);
  std::size_t add_raster(const Raster& raster);
  // Draws the keys on the board, and works out what each segment lights.
  void finish();

  [[nodiscard]] const std::vector<Key>& keys() const { return keys_; }

  // Draws the picture: the digits at the meter's levels, `lamps` (0 to 255 each) and the keys that are down.
  void draw(const LightMeter& digits, std::span<const std::uint8_t> lamps, const std::vector<bool>& down);
  // Then a raster's dots, columns / 8 bytes to a row, the high bit leftmost and 1 for ink.
  void draw_raster(std::size_t raster, std::span<const std::uint8_t> dots);
  [[nodiscard]] emu::VideoView view() const;

  // Where the keys are in the picture, as fractions of it, for the mouse.
  [[nodiscard]] std::vector<emu::OnScreenKeyboard::PictureKey> picture_keys() const;

private:
  // A pixel that a segment lights, and how much of the lit colour it takes.
  struct Lit {
    std::uint32_t at;
    std::uint8_t amount;
  };
  using LitPixels = std::vector<Lit>;

  void draw_key(Drawing& target, const Key& key, bool down) const;
  void build_seven(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments);
  void build_sixteen(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments);
  void build_fourteen(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments);
  void build_stroke(LitPixels& pixels, Point from, Point to, double thickness, double reach);
  void light(const LitPixels& pixels, const Colour& colour, int level);

  Drawing base_;    // nothing lit, no key down
  Drawing pressed_; // every key down
  std::vector<std::uint32_t> picture_;
  std::vector<Digit> digits_;
  std::vector<Lamp> lamps_;
  std::vector<Key> keys_;
  std::vector<Raster> rasters_;
  std::vector<std::array<LitPixels, LightMeter::kSegments>> segments_;
  std::vector<LitPixels> lamp_pixels_;
};

} // namespace vitrine::cores::boards
