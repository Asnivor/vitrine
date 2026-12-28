// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/boards/drawing.h"
#include "cores/boards/panel.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::handhelds {

using boards::Colour;
using boards::Drawing;
using boards::LightMeter;
using boards::Point;

// Something that lights up, wired between one of the display's grids and one of its segments (LightMeter's names).
struct Light {
  enum class Shape {
    Disc,   // `width` across, round `at`
    Box,    // its centre at `at`
    Stroke, // `width` thick, from `at` to `to`
    Sector, // a quarter of a ring round `at`: `width` across, `height` across its hole, towards `to`
  };
  int grid = 0;
  int segment = 0;
  Shape shape = Shape::Disc;
  Point at;
  double width = 0;
  double height = 0;
  Colour colour{255, 48, 32};
  double unlit = 0.16; // how much of the colour is seen when it is off; 0: nothing is
  bool ink = false;    // liquid crystal: it darkens what is behind it and doesn't shine
  double corner = 1;   // a Box's, or a Sector's distance from the lines that divide the ring
  Point to;
};

// The seven bars of a digit, which are segments a to g from `segment` on.
struct Digit {
  int grid = 0;
  int segment = 0;
  Point centre;
  double height = 40;
  Colour colour{255, 48, 32};
  bool point = false; // an eighth, the decimal point
};
void add_digit(std::vector<Light>& lights, const Digit& digit);
// A place for letters, of fourteen bars. After a to f come the left and the right half of the middle, the upper and the
// lower half of the upright, and the slanting ones: lower left, upper left, upper right and lower right.
void add_letter(std::vector<Light>& lights, const Digit& digit);

// Lettering that lights up as one.
struct Word {
  int grid = 0;
  int segment = 0;
  std::string_view text;
  Point centre;
  double height = 20;
  Colour colour{255, 48, 32};
  double weight = 0.13; // of the strokes, in the height
  double unlit = 0.12;  // as a Light's
};
void add_word(std::vector<Light>& lights, const Word& word);

struct Button {
  enum class Look {
    Bare, // the machine draws it, or a light lies over it: only the place is known here
    Round,
    Square,
  };
  // What it does besides, in the games that a button switches on and off.
  enum class Power { None, On, Off, Restart };
  std::string control; // the controller's button
  std::string host;    // its default keys and pad buttons
  int line = 0;        // the processor's line that asks for it
  int bits = 0;        // and what it then answers
  Look look = Look::Square;
  double x = 0; // the place that can be pressed
  double y = 0;
  double width = 0;
  double height = 0;
  std::string label; // of one line, or of two with a line feed between them
  Colour cap{226, 224, 216};
  Colour ink{28, 28, 30};
  Power power = Power::None;
};

// A slide switch. Its button moves it on by one position, and from the last to the first.
struct Switch {
  struct Position {
    std::string label;
    int line = 0; // as a button's; a bit less line for none
    int bits = 0;
    int cycles = 0; // what an instruction then takes, for a switch on the oscillator; 0: no change
  };
  std::string control;
  std::string host;
  std::string name; // for the message: "Skill level"
  std::vector<Position> positions;
  std::size_t first = 0; // where it stands in a new machine
  double x = 0;          // of its slot
  double y = 0;
  double width = 0; // longer across: it slides sideways, from the left; else from the top
  double height = 0;
  Colour knob{214, 212, 204};
  Colour ink{230, 230, 226};
  bool labels = true; // beside the positions
};

// The picture of a handheld game: its case, drawn once, on which lights glow, buttons go down and switches slide.
class Panel {
public:
  Panel(int width, int height, const Colour& behind) : base_(width, height, behind) {}

  // The case, to draw on before finish().
  [[nodiscard]] Drawing& surface() { return base_; }
  void finish(std::span<const Light> lights, std::span<const Button> buttons, std::span<const Switch> switches);

  // The picture with the lights as bright as the meter says, `down` for each button and `stand` for each switch.
  void draw(const LightMeter& meter, std::span<const bool> down, std::span<const std::size_t> stand);
  [[nodiscard]] emu::VideoView view() const;
  [[nodiscard]] std::vector<emu::OnScreenKeyboard::PictureKey> picture_keys() const { return places_; }

private:
  struct Lit {
    std::uint32_t at;
    std::uint8_t amount;
  };
  struct Glow {
    std::size_t grid = 0;
    std::size_t segment = 0;
    std::array<int, 3> colour{};
    bool ink = false;
    std::vector<Lit> pixels;
  };
  // A piece of the picture as it looks in another state.
  struct Patch {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;
  };

  void add_light(const Light& light);
  [[nodiscard]] static Patch cut(const Drawing& from, double x, double y, double width, double height);
  void paste(const Patch& patch);

  Drawing base_;
  std::vector<std::uint32_t> picture_;
  std::vector<Glow> glows_;
  std::vector<Patch> pressed_;
  std::vector<std::vector<Patch>> positions_; // of each switch
  std::vector<emu::OnScreenKeyboard::PictureKey> places_;
  std::array<int, 256> seen_{}; // how bright a light looks, by the share of the time that it is on
};

} // namespace vitrine::cores::handhelds
