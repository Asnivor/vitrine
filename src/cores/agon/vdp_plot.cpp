// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/context/graphics.h, context/viewport.h, agon_screen.h and vdu.h

#include "cores/agon/vdp.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace vitrine::agon {

namespace {

constexpr double kLogicalWidth = 1280;
constexpr int kLogicalHeight = 1024;

// Its points have 16 bits each way.
Point narrow(int x, int y) { return {static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)}; }
Point narrow(double x, double y) { return narrow(static_cast<int>(x), static_cast<int>(y)); }

Rect overlap(const Rect& a, const Rect& b) {
  return {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
}
bool meet(const Rect& a, const Rect& b) { return a.x1 <= b.x2 && a.x2 >= b.x1 && a.y1 <= b.y2 && a.y2 >= b.y1; }
Rect moved(const Rect& rect, Point by) { return {rect.x1 + by.x, rect.y1 + by.y, rect.x2 + by.x, rect.y2 + by.y}; }

constexpr std::array<Colour, 2> kPalette2{0x00, 0x3F};
constexpr std::array<Colour, 4> kPalette4{0x00, 0x30, 0x3C, 0x3F};
constexpr std::array<Colour, 8> kPalette8{0x00, 0x30, 0x0C, 0x3C, 0x03, 0x33, 0x0F, 0x3F};
constexpr std::array<Colour, 64> kPalette64{
    0x00, 0x20, 0x08, 0x28, 0x02, 0x22, 0x0A, 0x2A, 0x15, 0x30, 0x0C, 0x3C, 0x03, 0x33, 0x0F, 0x3F,
    0x01, 0x04, 0x05, 0x06, 0x07, 0x09, 0x0B, 0x0D, 0x0E, 0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17,
    0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x29, 0x2B,
    0x2C, 0x2D, 0x2E, 0x2F, 0x31, 0x32, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3D, 0x3E,
};

// VDU 25's codes: the lower three bits are how, the rest what.
constexpr std::uint8_t kPath = 0xD8;

} // namespace

// Coordinates: the program's are 1280 by 1024 with the origin at the lower left, or the screen's own.

Point Vdp::scale(int x, int y) {
  const Point p = narrow(x, y);
  if (!context().logical) {
    return p;
  }
  return narrow(p.x / (kLogicalWidth / canvas_.width()),
                -static_cast<double>(p.y) / (static_cast<double>(kLogicalHeight) / canvas_.height()));
}

Point Vdp::to_program(int x, int y) {
  const Point p = narrow(x, y);
  if (!context().logical) {
    return p;
  }
  return narrow(p.x * (kLogicalWidth / canvas_.width()),
                (canvas_.height() - 1 - p.y) * (static_cast<double>(kLogicalHeight) / canvas_.height()));
}

Point Vdp::to_screen(int x, int y) {
  const Point p = scale(x, y);
  return narrow(context().origin.x + p.x, context().origin.y + p.y);
}

void Vdp::set_origin(int x, int y) {
  Context& c = context();
  Point origin = scale(x, y);
  Point by;
  if (c.logical) {
    origin = narrow(origin.x, canvas_.height() - 1 + origin.y);
    by = narrow((origin.x - c.origin.x) * (kLogicalWidth / canvas_.width()),
                -static_cast<double>(origin.y - c.origin.y) * (static_cast<double>(kLogicalHeight) / canvas_.height()));
  } else {
    by = narrow(origin.x - c.origin.x, origin.y - c.origin.y);
  }
  c.program = narrow(c.program.x - by.x, c.program.y - by.y);
  c.program_origin = narrow(x, y);
  c.origin = origin;
}

// To the last point, with the windows and the text cursor
void Vdp::shift_origin() {
  Context& c = context();
  const Point by{c.p1.x - c.origin.x, c.p1.y - c.origin.y};
  c.text_view = overlap(moved(c.text_view, by), c.whole);
  c.graphics_view = overlap(moved(c.graphics_view, by), c.whole);
  c.origin = c.p1;
  c.program_origin = c.program;
  c.program = {};
  c.text_cursor = narrow(c.text_cursor.x + by.x, c.text_cursor.y + by.y);
  keep_cursor_in(c.text_view);
}

void Vdp::set_logical(bool on) {
  Context& c = context();
  if (on == c.logical) {
    return;
  }
  const double by_x = kLogicalWidth / canvas_.width();
  const double by_y = static_cast<double>(kLogicalHeight) / canvas_.height();
  c.origin.y = canvas_.height() - c.origin.y - 1;
  c.logical = on;
  if (on) {
    c.program = narrow(c.program.x * by_x, kLogicalHeight - c.program.y * by_y);
    c.program_origin = narrow(c.origin.x * by_x, kLogicalHeight - c.origin.y * by_y);
  } else {
    c.program = narrow(c.program.x / by_x, canvas_.height() - c.program.y / by_y);
    c.program_origin = c.origin;
  }
}

void Vdp::push_point(Point point) {
  Context& c = context();
  c.step = narrow(point.x - c.p1.x, point.y - c.p1.y);
  c.p3 = c.p2;
  c.p2 = c.p1;
  c.p1 = point;
}

void Vdp::push_program_point(int x, int y) {
  context().program = narrow(x, y);
  push_point(to_screen(x, y));
}

// Between the last two points
Rect Vdp::graphics_rect() {
  const Context& c = context();
  return overlap(c.whole, {std::min(c.p1.x, c.p2.x), std::min(c.p1.y, c.p2.y), std::max(c.p1.x, c.p2.x),
                           std::max(c.p1.y, c.p2.y)});
}

// Colours

void Vdp::set_text_colour(std::uint8_t colour) {
  if (teletext_mode_) {
    return;
  }
  Context& c = context();
  const auto number = static_cast<std::uint8_t>(colour % canvas_.colours());
  const bool in_use = c.plotting_text && c.text_active;
  if (colour < 64) {
    c.text_colour = palette_[number];
    c.text_number = number;
    if (in_use) {
      canvas_.pen = c.text_colour;
    }
  } else if (colour >= 128 && colour < 192) {
    c.text_back = palette_[number];
    c.text_back_number = number;
    if (in_use) {
      canvas_.brush = c.text_back;
    }
  }
  update_shape();
}

void Vdp::set_graphics_colour(std::uint8_t mode, std::uint8_t colour) {
  if (teletext_mode_) {
    return;
  }
  Context& c = context();
  c.plotting_text = false;
  if (mode > 7) {
    return;
  }
  const auto number = static_cast<std::uint8_t>(colour % canvas_.colours());
  if (colour < 64) {
    c.graphics_colour = palette_[number];
    c.graphics_number = number;
  } else if (colour >= 128 && colour < 192) {
    c.graphics_back = palette_[number];
    c.graphics_back_number = number;
  }
  (colour < 128 ? c.graphics_paint : c.graphics_back_paint).mode = static_cast<PaintMode>(mode);
}

void Vdp::set_palette(std::uint8_t number, Colour colour) {
  const int index = number & (canvas_.colours() - 1);
  palette_[static_cast<std::size_t>(index)] = colour;
  if (canvas_.colours() < 64) {
    if (number < canvas_.colours()) {
      canvas_.set_palette(number, colour);
    }
    canvas_.palette_changed();
  }
}

void Vdp::restore_palette() {
  if (teletext_mode_) {
    return;
  }
  const int colours = canvas_.colours();
  for (std::size_t i = 0; i < palette_.size(); ++i) {
    const std::size_t index = i % static_cast<std::size_t>(colours);
    palette_[i] = colours == 2   ? kPalette2[index]
                  : colours == 4 ? kPalette4[index]
                  : colours == 8 ? kPalette8[index]
                                 : kPalette64[index];
    if (colours < 64 && i < static_cast<std::size_t>(colours)) {
      canvas_.set_palette(static_cast<int>(i), palette_[i]);
    }
  }
  canvas_.palette_changed();
}

// What was chosen by number follows its number's colour.
void Vdp::update_colours(std::uint8_t number, Colour colour) {
  for (auto& [id, stack] : contexts_) {
    for (Context& c : stack) {
      c.plotting_text = false;
      if (number == c.text_number) {
        c.text_colour = colour;
      }
      if (number == c.text_back_number) {
        c.text_back = colour;
      }
      if (number == c.text_number || number == c.text_back_number) {
        c.shape.colour = c.text_colour ^ c.text_back;
        c.shape.visible = c.cursor_enabled && c.text_active;
        c.cursor_hidden = false;
      }
      if (number == c.graphics_number) {
        c.graphics_colour = colour;
      }
      if (number == c.graphics_back_number) {
        c.graphics_back = colour;
      }
    }
  }
}

std::uint8_t Vdp::number_of(Colour colour) const {
  const auto end = palette_.begin() + canvas_.colours();
  const auto found = std::find(palette_.begin(), end, colour);
  return found == end ? 0 : static_cast<std::uint8_t>(found - palette_.begin());
}

void Vdp::palette_command() {
  const int number = read();
  const int physical = read();
  const int red = read();
  const int green = read();
  const int blue = read();
  if (blue < 0) {
    return;
  }
  Colour colour = 0;
  if (physical == 255) {
    colour = static_cast<Colour>((red >> 6) << 4 | (green >> 6) << 2 | blue >> 6);
  } else if (physical < 64) {
    colour = static_cast<Colour>(physical);
  } else {
    return;
  }
  const auto logical = static_cast<std::uint8_t>(number & (canvas_.colours() - 1));
  set_palette(logical, colour);
  update_colours(logical, colour);
  tell_palette(logical, colour);
}

void Vdp::set_line_pattern(std::span<const std::uint8_t, 8> pattern) {
  Context& c = context();
  std::ranges::copy(pattern, c.pattern.begin());
  canvas_.set_line_pattern(c.pattern);
}

void Vdp::set_line_pattern_length(std::uint8_t length) {
  Context& c = context();
  c.pattern_length = length == 0 ? 8 : length;
  if (length == 0) {
    c.pattern.fill(0xAA);
    canvas_.set_line_pattern(c.pattern);
  }
  canvas_.set_line_pattern_length(length);
}

void Vdp::reset_painting() {
  Context& c = context();
  c.graphics_back_number = 0;
  c.text_back_number = 0;
  c.graphics_number = static_cast<std::uint8_t>(15 % canvas_.colours());
  c.text_number = c.graphics_number;
  c.graphics_colour = 0x3F;
  c.graphics_back = 0;
  c.graphics_paint.mode = PaintMode::Set;
  c.graphics_back_paint.mode = PaintMode::Set;
  update_shape();
}

void Vdp::reset_options() {
  Context& c = context();
  c.line_thickness = 1;
  canvas_.pen_width = 1;
  c.bitmap = kFirstBitmap;
  set_line_pattern_length(0);
  c.transform = kNone;
}

void Vdp::reset_positions() {
  Context& c = context();
  set_origin(0, 0);
  for (int i = 0; i < 3; ++i) {
    push_program_point(0, 0);
  }
  canvas_.move_to(c.p1.x, c.p1.y);
  c.graphics_view = {0, 0, canvas_.width() - 1, canvas_.height() - 1};
}

// Drawing

// The low two bits: 1 is the foreground, 2 reverses what is there and 3 is the background.
void Vdp::graphics_options(std::uint8_t mode) {
  const Context& c = context();
  canvas_.set_clip(c.graphics_view);
  switch (mode & 3) {
  case 1:
    canvas_.pen = c.graphics_colour;
    canvas_.paint = c.graphics_paint;
    break;
  case 2:
    canvas_.paint = c.graphics_paint;
    canvas_.paint.mode = PaintMode::Invert;
    break;
  case 3:
    canvas_.pen = c.graphics_back;
    canvas_.paint = c.graphics_back_paint;
    break;
  default:
    break;
  }
}

void Vdp::graphics_fill(std::uint8_t mode) {
  if ((mode & 3) == 1) {
    canvas_.brush = context().graphics_colour;
  } else if ((mode & 3) == 3) {
    canvas_.brush = context().graphics_back;
  }
}

bool Vdp::plot(int x, int y, std::uint8_t code) {
  enum Shape : std::uint8_t {
    LastLine = 0x38,
    Dot = 0x40,
    RowLeftToBack = 0x48,
    Triangle = 0x50,
    RowRightFromBack = 0x58,
    Rectangle = 0x60,
    RowLeftFromFront = 0x68,
    Parallelogram = 0x70,
    RowRightToFront = 0x78,
    FloodToBack = 0x80,
    FloodFromFront = 0x88,
    Circle = 0x90,
    Disc = 0x98,
    Arc = 0xA0,
    Segment = 0xA8,
    Sector = 0xB0,
    Copy = 0xB8,
    Ellipse = 0xC0,
    FilledEllipse = 0xC8,
    Picture = 0xE8,
  };
  Context& c = context();
  const auto mode = static_cast<std::uint8_t>(code & 7);
  const auto what = static_cast<std::uint8_t>(code & 0xF8);
  c.plotting_text = false;
  if (mode < 4) {
    push_program_point(c.program.x + x, c.program.y + y);
  } else {
    push_program_point(x, y);
  }
  if ((c.last_plot & 0xF8) == kPath && (c.last_plot & 0xFB) != (code & 0xFB)) {
    finish_path(c.last_plot & 3);
  }
  graphics_options(mode);

  const auto after_fill = [&] {
    const Point at = canvas_.position();
    const Point p = to_program(at.x, at.y);
    push_program_point(p.x, p.y);
  };
  const auto fill_row = [&](bool scan_left, bool to_match, Colour match) {
    canvas_.move_to(c.p1.x, c.p1.y);
    canvas_.fill_row(match, scan_left, to_match);
    after_fill();
  };
  const auto flood = [&](bool to_match, Colour match) {
    canvas_.move_to(c.p1.x, c.p1.y);
    canvas_.flood_fill(match, to_match);
    spend(static_cast<std::uint32_t>(canvas_.width() * canvas_.height()) / 4);
    after_fill();
  };
  // The time for as much as a rectangle about the points holds
  const auto spend_area = [&] {
    const int width = std::min(std::abs(c.p1.x - c.p2.x), canvas_.width());
    const int height = std::min(std::abs(c.p1.y - c.p2.y), canvas_.height());
    spend(static_cast<std::uint32_t>(width * height) / 8);
  };

  bool goes_on = false;
  if ((mode & 3) != 0) {
    if (what <= LastLine) {
      if (!c.text_active) {
        canvas_.move_to(c.p2.x, c.p2.y);
      }
      canvas_.line = {.dotted = (what & 0x10) != 0, .omit_first = (what & 0x20) != 0, .omit_last = (what & 8) != 0};
      canvas_.line_to(c.p1.x, c.p1.y);
      spend(static_cast<std::uint32_t>(std::max(std::abs(c.step.x), std::abs(c.step.y))) & 0x7FF);
    }
    switch (what) {
    case Dot:
      canvas_.set_pixel(c.p1.x, c.p1.y);
      break;
    case RowLeftToBack:
      fill_row(true, false, c.graphics_back);
      break;
    case RowRightFromBack:
      fill_row(false, true, c.graphics_back);
      break;
    case RowLeftFromFront:
      fill_row(true, true, c.graphics_colour);
      break;
    case RowRightToFront:
      fill_row(false, false, c.graphics_colour);
      break;
    case FloodToBack:
      flood(false, c.graphics_back);
      break;
    case FloodFromFront:
      flood(true, c.graphics_colour);
      break;
    case Triangle: {
      graphics_fill(mode);
      const std::array<Point, 3> points{c.p3, c.p2, c.p1};
      canvas_.fill_path(points);
      spend_area();
      break;
    }
    case Parallelogram: {
      graphics_fill(mode);
      const std::array<Point, 4> points{c.p3, c.p2, c.p1, narrow(c.p1.x + c.p3.x - c.p2.x, c.p1.y + c.p3.y - c.p2.y)};
      canvas_.fill_path(points);
      spend_area();
      break;
    }
    case Rectangle:
      graphics_fill(mode);
      canvas_.fill_rectangle({c.p2.x, c.p2.y, c.p1.x, c.p1.y});
      spend_area();
      break;
    case Circle:
    case Disc: {
      const bool wide = static_cast<float>(canvas_.width()) / static_cast<float>(canvas_.height()) > 2;
      const double size = 2 * std::sqrt(c.step.x * c.step.x + c.step.y * c.step.y * (wide ? 4 : 1));
      const auto width = static_cast<int>(size);
      const auto height = static_cast<int>(wide ? size / 2 : size);
      canvas_.move_to(c.p2.x, c.p2.y);
      if (what == Circle) {
        canvas_.draw_ellipse(width, height);
      } else {
        graphics_fill(mode);
        canvas_.fill_ellipse(width, height);
      }
      spend(static_cast<std::uint32_t>(std::min(width, canvas_.width()) * std::min(height, canvas_.height())) / 8);
      break;
    }
    case Ellipse:
    case FilledEllipse: {
      const int width = 2 * std::abs(c.p2.x - c.p3.x);
      const int height = 2 * std::abs(c.p1.y - c.p3.y);
      canvas_.move_to(c.p3.x, c.p3.y);
      if (what == Ellipse) {
        canvas_.draw_sheared_ellipse(width, height, c.p1.x - c.p3.x);
      } else {
        graphics_fill(mode);
        canvas_.fill_sheared_ellipse(width, height, c.p1.x - c.p3.x);
      }
      spend(static_cast<std::uint32_t>(std::min(width, canvas_.width()) * std::min(height, canvas_.height())) / 8);
      break;
    }
    case Arc:
      canvas_.move_to(c.p3.x, c.p3.y);
      canvas_.draw_arc(c.p2, c.p1);
      break;
    case Segment:
      graphics_fill(mode);
      canvas_.move_to(c.p3.x, c.p3.y);
      canvas_.fill_segment(c.p2, c.p1);
      spend_area();
      break;
    case Sector:
      graphics_fill(mode);
      canvas_.move_to(c.p3.x, c.p3.y);
      canvas_.fill_sector(c.p2, c.p1);
      spend_area();
      break;
    case Copy:
      copy_or_move(mode);
      break;
    case kPath:
      if (c.path.empty()) {
        c.path = {c.p3, c.p2};
      }
      c.path.push_back(c.p1);
      goes_on = true;
      break;
    case Picture:
      if ((mode & 3) == 3) {
        canvas_.paint = c.graphics_back_paint;
        canvas_.paint.swap = true;
      }
      draw_bitmap(c.p1.x, c.p1.y, true, false);
      c.plotting_text = false;
      break;
    default:
      break;
    }
  }
  c.last_plot = code;
  canvas_.move_to(c.p1.x, c.p1.y);
  return goes_on;
}

void Vdp::finish_path(std::uint8_t mode) {
  Context& c = context();
  if (c.path.size() >= 3) {
    graphics_options(mode);
    graphics_fill(mode);
    canvas_.fill_path(c.path);
    spend(static_cast<std::uint32_t>(canvas_.width() * canvas_.height()) / 32);
  }
  c.path.clear();
}

// The rectangle of the two points before goes to where the last is its lower left corner.
void Vdp::copy_or_move(std::uint8_t mode) {
  const Context& c = context();
  const int width = std::abs(c.p3.x - c.p2.x);
  const int height = std::abs(c.p3.y - c.p2.y);
  const Rect from{std::min(c.p3.x, c.p2.x), std::min(c.p3.y, c.p2.y), std::min(c.p3.x, c.p2.x) + width,
                  std::min(c.p3.y, c.p2.y) + height};
  const Point at = narrow(c.p1.x, c.p1.y - height);
  const Rect seen = overlap(from, c.whole);
  canvas_.copy_rectangle(seen, at.x, at.y);
  spend(static_cast<std::uint32_t>(std::max(0, (seen.x2 - seen.x1 + 1) * (seen.y2 - seen.y1 + 1))) / 4);
  if (mode != 1 && mode != 5) {
    return;
  }
  // Moved: what the copy doesn't cover is cleared.
  canvas_.brush = c.graphics_back;
  canvas_.paint = c.graphics_back_paint;
  canvas_.paint.mode = PaintMode::Set;
  const Rect to{at.x, at.y, at.x + width, at.y + height};
  if (!meet(from, to)) {
    canvas_.fill_rectangle(from);
    return;
  }
  const Rect both = overlap(from, to);
  const auto clear = [&](Rect part) {
    canvas_.set_clip(part);
    canvas_.fill_rectangle(from);
  };
  if (both.x1 > from.x1) {
    clear({from.x1, from.y1, both.x1 - 1, from.y2});
  }
  if (both.x2 < from.x2) {
    clear({both.x2 + 1, from.y1, from.x2, from.y2});
  }
  if (both.y1 > from.y1) {
    clear({from.x1, from.y1, from.x2, both.y1 - 1});
  }
  if (both.y2 < from.y2) {
    clear({from.x1, both.y2 + 1, from.x2, from.y2});
  }
}

void Vdp::draw_bitmap(int x, int y, bool from_below, bool force_set) {
  Context& c = context();
  const Bitmap* const picture = bitmap(c.bitmap);
  if (picture == nullptr) {
    return;
  }
  if (force_set) {
    canvas_.paint = c.graphics_paint;
    canvas_.paint.mode = PaintMode::Set;
  }
  const Point at = narrow(x, from_below && c.logical ? y + 1 - picture->height : y);
  spend(static_cast<std::uint32_t>(picture->width * picture->height) / 4);
  if (c.transform != kNone && buffer(c.transform) != nullptr) {
    Matrix matrix{};
    Matrix inverse{};
    if (transform_of(c.transform, matrix, inverse)) {
      canvas_.draw_bitmap(at.x, at.y, picture->view(), matrix, inverse);
      return;
    }
    c.transform = kNone;
  }
  canvas_.draw_bitmap(at.x, at.y, picture->view());
}

void Vdp::clg() {
  Context& c = context();
  canvas_.pen = c.graphics_colour;
  canvas_.brush = c.graphics_back;
  canvas_.paint = c.graphics_back_paint;
  canvas_.set_clip(c.graphics_view);
  if (teletext_mode_) {
    teletext_.clear();
  } else {
    canvas_.fill_rectangle(c.graphics_view);
    spend(static_cast<std::uint32_t>(canvas_.width() * canvas_.height()) / 16);
  }
  c.plotting_text = false;
  push_program_point(0, 0);
}

} // namespace vitrine::agon
