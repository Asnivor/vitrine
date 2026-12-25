// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/acornsys/front_panel.h"

#include "cores/acornsys/keyboard.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace vitrine::cores::acornsys {

namespace {

struct Point {
  double x = 0, y = 0;
};

struct Colour {
  double r = 0, g = 0, b = 0;
};

constexpr Colour kBoard{14, 116, 82};
constexpr Colour kTrack{22, 142, 100};
constexpr Colour kPanel{226, 227, 233};
constexpr Colour kInk{24, 24, 26};
constexpr Colour kKeyTop{250, 236, 134};
constexpr Colour kKeySide{176, 160, 84};
constexpr Colour kSlot{52, 48, 40};

std::uint32_t pack(const Colour& c) {
  const auto channel = [](double v) { return static_cast<std::uint32_t>(std::clamp(v + 0.5, 0.0, 255.0)); };
  return 0xFF000000u | (channel(c.r) << 16) | (channel(c.g) << 8) | channel(c.b);
}

Colour unpack(std::uint32_t v) {
  return {static_cast<double>((v >> 16) & 0xFF), static_cast<double>((v >> 8) & 0xFF), static_cast<double>(v & 0xFF)};
}

Colour mix(const Colour& a, const Colour& b, double t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

double length(double x, double y) { return std::sqrt(x * x + y * y); }

// The distance from a point to a line, and to a rounded box's edge (negative inside it).
double line_distance(Point p, Point a, Point b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double squared = dx * dx + dy * dy;
  const double t = squared > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / squared, 0.0, 1.0) : 0.0;
  return length(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

double box_distance(Point p, Point centre, double half_width, double half_height, double radius) {
  const double x = std::abs(p.x - centre.x) - half_width + radius;
  const double y = std::abs(p.y - centre.y) - half_height + radius;
  return length(std::max(x, 0.0), std::max(y, 0.0)) + std::min(std::max(x, y), 0.0) - radius;
}

// Paints wherever `distance` is under 0, its edge smoothed over a pixel.
class Canvas {
public:
  explicit Canvas(std::vector<std::uint32_t>& pixels) : pixels_(pixels) {}

  template <class Distance, class Paint>
  void fill(double left, double top, double right, double bottom, Distance&& distance, Paint&& paint) {
    const int x0 = std::max(0, static_cast<int>(std::floor(left)) - 1);
    const int y0 = std::max(0, static_cast<int>(std::floor(top)) - 1);
    const int x1 = std::min(FrontPanel::kWidth, static_cast<int>(std::ceil(right)) + 1);
    const int y1 = std::min(FrontPanel::kHeight, static_cast<int>(std::ceil(bottom)) + 1);
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        const Point p{x + 0.5, y + 0.5};
        const double cover = std::clamp(0.5 - distance(p), 0.0, 1.0);
        if (cover > 0) {
          auto& pixel = pixels_[static_cast<std::size_t>(y) * FrontPanel::kWidth + static_cast<std::size_t>(x)];
          pixel = pack(mix(unpack(pixel), paint(p), cover));
        }
      }
    }
  }

  void box(Point centre, double half_width, double half_height, double radius, const Colour& colour) {
    fill(centre.x - half_width, centre.y - half_height, centre.x + half_width, centre.y + half_height,
         [&](Point p) { return box_distance(p, centre, half_width, half_height, radius); },
         [&](Point) { return colour; });
  }

  void line(Point a, Point b, double width, const Colour& colour) {
    const double half = width / 2;
    fill(std::min(a.x, b.x) - half, std::min(a.y, b.y) - half, std::max(a.x, b.x) + half, std::max(a.y, b.y) + half,
         [&](Point p) { return line_distance(p, a, b) - half; }, [&](Point) { return colour; });
  }

  void disc(Point centre, double radius, const Colour& colour) {
    fill(centre.x - radius, centre.y - radius, centre.x + radius, centre.y + radius,
         [&](Point p) { return length(p.x - centre.x, p.y - centre.y) - radius; }, [&](Point) { return colour; });
  }

private:
  std::vector<std::uint32_t>& pixels_;
};

// ---- the legends, drawn as strokes ----

// A stroke of a legend, in a cell 10 wide and 14 high with its baseline at 14: a straight line from a, b to c, d, or
// (`arc`) part of the ellipse round a, b with the radii c, d, from `from` to `to` degrees, clockwise from the right.
struct Stroke {
  bool arc;
  double a, b, c, d;
  double from = 0, to = 360;
};

struct Glyph {
  char name;
  double width;
  std::vector<Stroke> strokes;
};

const std::vector<Glyph>& glyphs() {
  static const std::vector<Glyph> kGlyphs = {
      {'0', 10, {{true, 5, 7, 4, 7}}},
      {'1', 10, {{false, 2.3, 3, 5.6, 0}, {false, 5.6, 0, 5.6, 14}}},
      {'2', 10, {{true, 5, 4, 4, 4, 180, 395}, {false, 8.28, 6.3, 1, 14}, {false, 1, 14, 9, 14}}},
      {'3', 10, {{true, 5, 3.7, 3.6, 3.7, 190, 450}, {true, 5, 10.7, 4.1, 3.3, 270, 530}}},
      {'4', 10, {{false, 7, 14, 7, 0}, {false, 7, 0, 1, 9.8}, {false, 1, 9.8, 9.4, 9.8}}},
      {'5', 10, {{false, 8.5, 0, 2.5, 0}, {false, 2.5, 0, 1.6, 7}, {true, 4.9, 9.4, 4.1, 4.6, 215, 520}}},
      {'6', 10, {{true, 5, 9.6, 4, 4.4}, {true, 8, 9.6, 7, 9.6, 180, 255}, {true, 5.8, 3.4, 2.8, 3.4, 262, 340}}},
      {'7', 10, {{false, 1, 0, 9, 0}, {false, 9, 0, 4, 14}}},
      {'8', 10, {{true, 5, 3.6, 3.4, 3.6}, {true, 5, 10.6, 4.1, 3.4}}},
      {'9', 10, {{true, 5, 4.4, 4, 4.4}, {true, 2, 4.4, 7, 9.6, 0, 75}, {true, 4.2, 10.6, 2.8, 3.4, 82, 160}}},
      {'a', 10, {{true, 4.7, 7.2, 3.4, 3, 200, 360}, {false, 8.1, 7.2, 8.1, 14}, {true, 4.6, 11.3, 3.5, 2.7}}},
      {'b', 10, {{false, 1.5, 0, 1.5, 14}, {true, 5, 9.2, 3.5, 4.8}}},
      {'c', 10, {{true, 5, 9.2, 4, 4.8, 45, 315}}},
      {'d', 10, {{false, 8.5, 0, 8.5, 14}, {true, 5, 9.2, 3.5, 4.8}}},
      {'e', 10, {{true, 5, 9.2, 4, 4.8, 45, 360}, {false, 1, 9.2, 9, 9.2}}},
      {'f', 8, {{true, 7, 3, 3, 3, 180, 285}, {false, 4, 3, 4, 14}, {false, 1.6, 4.8, 7, 4.8}}},
      {'g', 10, {{true, 5, 9, 3.5, 4.6}, {false, 8.5, 4.4, 8.5, 14.5}, {true, 5, 14.5, 3.5, 3.6, 0, 155}}},
      {'l', 6, {{false, 3, 0, 3, 14}}},
      {'m',
       12,
       {{false, 0.5, 4.4, 0.5, 14},
        {true, 3.25, 7.2, 2.75, 2.8, 180, 360},
        {false, 6, 7.2, 6, 14},
        {true, 8.75, 7.2, 2.75, 2.8, 180, 360},
        {false, 11.5, 7.2, 11.5, 14}}},
      {'p', 10, {{false, 1.5, 4.4, 1.5, 18}, {true, 5, 9.2, 3.5, 4.8}}},
      {'r', 7, {{false, 2, 4.4, 2, 14}, {true, 5.5, 8.2, 3.5, 3.6, 180, 285}}},
      {'s', 9, {{true, 4.5, 6.8, 3.3, 2.5, 90, 330}, {true, 4.5, 11.6, 3.6, 2.4, 270, 510}}},
      {'t', 7, {{false, 3, 1, 3, 11.8}, {true, 5.2, 11.8, 2.2, 2.2, 80, 180}, {false, 0.8, 4.8, 6, 4.8}}},
      {'^', 10, {{false, 1.4, 13, 5, 3}, {false, 5, 3, 8.6, 13}}},
      {'v', 10, {{false, 1.4, 3, 5, 13}, {false, 5, 13, 8.6, 3}}},
  };
  return kGlyphs;
}

void draw_legend(Canvas& canvas, std::string_view text, Point centre, double height) {
  const double scale = height / 14.0;
  const double weight = 1.5 * scale;
  constexpr double kSpace = 2.6;
  const auto find = [](char c) {
    return std::ranges::find(glyphs(), c, &Glyph::name);
  };
  double width = -kSpace;
  for (const char c : text) {
    width += find(c)->width + kSpace;
  }
  double x = centre.x - width * scale / 2;
  const double y = centre.y - 7 * scale;
  for (const char c : text) {
    const auto glyph = find(c);
    const auto at = [&](double gx, double gy) { return Point{x + gx * scale, y + gy * scale}; };
    for (const Stroke& stroke : glyph->strokes) {
      if (!stroke.arc) {
        canvas.line(at(stroke.a, stroke.b), at(stroke.c, stroke.d), weight, kInk);
        continue;
      }
      const auto on_arc = [&](double degrees) {
        const double angle = degrees * std::numbers::pi / 180.0;
        return at(stroke.a + stroke.c * std::cos(angle), stroke.b + stroke.d * std::sin(angle));
      };
      const int pieces = std::max(2, static_cast<int>((stroke.to - stroke.from) / 12.0));
      for (int i = 0; i < pieces; ++i) {
        const double step = (stroke.to - stroke.from) / pieces;
        canvas.line(on_arc(stroke.from + i * step), on_arc(stroke.from + (i + 1) * step), weight, kInk);
      }
    }
    x += (glyph->width + kSpace) * scale;
  }
}

// ---- where things are: measured from a photograph 1920 pixels wide ----

constexpr double kScale = 0.70;
constexpr double kOriginX = 505;
constexpr double kOriginY = 133;
Point place(double x, double y) { return {(x - kOriginX) * kScale, (y - kOriginY) * kScale}; }

constexpr std::array<double, 6> kKeyX = {808, 948, 1088, 1226, 1418, 1553};
constexpr std::array<double, 5> kKeyY = {453, 595, 733, 873, 1005};
constexpr double kKeyHalfWidth = 50 * kScale;
constexpr double kKeyHalfHeight = 31 * kScale;

Point key_centre(std::size_t key) {
  const PadKey& pad = pad_keys()[key];
  return place(kKeyX[static_cast<std::size_t>(pad.panel_column)], kKeyY[static_cast<std::size_t>(pad.panel_row)]);
}

// The display's digits: nine across, of which the leftmost stays dark.
constexpr double kDigitPitch = 59 * kScale;
Point digit_centre(int digit) { return place(776 + 59.0 * (digit + 1), 322); }

} // namespace

FrontPanel::FrontPanel() {
  base_.assign(static_cast<std::size_t>(kWidth) * kHeight, pack(kBoard));
  draw_background();
  pressed_ = base_;
  for (std::size_t key = 0; key < pad_keys().size(); ++key) {
    draw_key(base_, key, false);
    draw_key(pressed_, key, true);
  }
  picture_ = base_;
  build_segments();
}

void FrontPanel::draw_background() {
  Canvas canvas(base_);
  // the circuit board: its tracks, two chips beside the panel, and the edge connector's side
  for (int i = 0; i < 9; ++i) {
    const double y = 40 + i * 78;
    canvas.line({0, y}, {60, y}, 5, kTrack);
    canvas.line({60, y}, {96, y + 34}, 5, kTrack);
    canvas.line({96, y + 34}, {140, y + 34}, 5, kTrack);
  }
  for (int i = 0; i < 16; ++i) {
    const double y = 60 + i * 24;
    canvas.line({826, y - 40}, {872, y}, 3, kTrack);
    canvas.line({872, y}, {960, y}, 3, kTrack);
    canvas.disc({884, y}, 6, {168, 172, 170});
    canvas.disc({884, y}, 2.4, {70, 74, 72});
    canvas.box({930, y}, 34, 5.5, 1, {176, 168, 136});
  }
  for (const double y : {150.0, 330.0, 510.0}) {
    for (int pin = 0; pin < 5; ++pin) {
      canvas.box({14.0 + pin * 24, y - 42}, 5, 9, 1, {196, 200, 202});
      canvas.box({14.0 + pin * 24, y + 42}, 5, 9, 1, {196, 200, 202});
    }
    canvas.box({40, y}, 78, 36, 3, {34, 34, 38});
    canvas.line({-10, y - 30}, {112, y - 30}, 2, {58, 58, 64});
  }

  // the panel, with a shadow, and its four plastic screws
  const Point centre = place(1183, 649);
  const double half_width = 481 * kScale;
  const double half_height = 491 * kScale;
  canvas.box({centre.x + 5, centre.y + 6}, half_width, half_height, 3, {8, 74, 52});
  canvas.fill(centre.x - half_width, centre.y - half_height, centre.x + half_width, centre.y + half_height,
              [&](Point p) { return box_distance(p, centre, half_width, half_height, 2); },
              [&](Point p) { return mix(kPanel, {206, 208, 216}, p.y / kHeight); });
  for (const Point screw : {place(767, 1102), place(1590, 1092), place(1612, 200)}) {
    canvas.disc({screw.x + 2, screw.y + 2}, 18, {180, 182, 188});
    canvas.disc(screw, 18, {214, 226, 208});
    canvas.disc(screw, 15, {228, 238, 222});
    canvas.line({screw.x - 9, screw.y - 9}, {screw.x + 9, screw.y + 9}, 4, {168, 184, 164});
  }

  // the acorn
  const Point acorn = place(1388, 318);
  const double w = 53 * kScale;
  canvas.fill(acorn.x - w, acorn.y - 70, acorn.x + w, acorn.y - 2,
              [&](Point p) {
                const double x = (p.x - acorn.x) / (w * 0.94);
                const double y = (p.y - acorn.y + 2) / 66.0;
                return std::max((length(x, y) - 1.0) * w, p.y - acorn.y + 2);
              },
              [](Point) { return kInk; });
  canvas.fill(acorn.x - w, acorn.y + 3, acorn.x + w, acorn.y + 40,
              [&](Point p) {
                const double x = (p.x - acorn.x) / w;
                const double y = (p.y - acorn.y - 3) / 35.0;
                return std::max((length(x, y) - 1.0) * 35.0, acorn.y + 3 - p.y);
              },
              [](Point) { return kInk; });
  canvas.line({acorn.x - 2, acorn.y + 36}, {acorn.x - 6, acorn.y + 46}, 4, kInk);
  canvas.line({acorn.x - 38, acorn.y + 36}, {acorn.x + 37, acorn.y + 58}, 4, kInk);

  // the ribbon that the display hangs on, then the display: a dark board, a clear cover and nine lenses
  const Point ribbon = place(1022, 462);
  canvas.box({ribbon.x, ribbon.y}, 232 * kScale, 44 * kScale, 6, {120, 122, 134});
  for (int i = 0; i < 24; ++i) {
    const double x = ribbon.x + (i - 11.5) * 19.2 * kScale;
    canvas.line({x, ribbon.y - 26}, {x, ribbon.y + 26}, 8, {164, 166, 180});
    canvas.line({x - 2, ribbon.y - 26}, {x - 2, ribbon.y + 26}, 2.4, {196, 198, 210});
  }
  const Point display = place(1012, 306);
  canvas.box({display.x + 4, display.y + 6}, 297 * kScale, 98 * kScale, 3, {150, 152, 160});
  canvas.box(display, 297 * kScale, 98 * kScale, 3, {16, 58, 60});
  canvas.box({display.x, display.y + 4}, 288 * kScale, 78 * kScale, 6, {74, 34, 30});
  canvas.fill(display.x - 200, display.y - 50, display.x + 200, display.y + 58,
              [&](Point p) { return box_distance(p, {display.x, display.y + 4}, 284 * kScale, 74 * kScale, 5); },
              [&](Point p) {
                const double t = std::clamp((p.y - display.y + 48) / 104.0, 0.0, 1.0);
                return mix({66, 24, 24}, {34, 10, 12}, t);
              });
  canvas.box({display.x, display.y - 36}, 280 * kScale, 5, 4, {112, 70, 66});
  for (int digit = -1; digit < kDigits; ++digit) {
    const Point c = digit_centre(digit);
    const double half = kDigitPitch / 2;
    canvas.fill(c.x - half, c.y - 30, c.x + half, c.y + 30,
                [&](Point p) { return box_distance(p, c, half - 1, 29, 14); },
                [&](Point p) {
                  // a lens: darker at its rim, with a highlight at the top
                  const double rim = std::clamp(-box_distance(p, c, half - 1, 29, 14) / 6.0, 0.0, 1.0);
                  const double shine = std::exp(-(std::pow((p.x - c.x) / 11, 2) + std::pow((p.y - c.y + 23) / 3.2, 2)));
                  return mix(mix({92, 48, 46}, {38, 10, 12}, rim), {214, 180, 176}, shine * 0.55);
                });
  }

  // the legends above the keys
  for (std::size_t key = 0; key < pad_keys().size(); ++key) {
    const Point c = key_centre(key);
    draw_legend(canvas, pad_keys()[key].legend, {c.x, c.y - 73 * kScale}, 25);
  }
}

FrontPanel::Rect FrontPanel::key_rect(std::size_t key) {
  const Point c = key_centre(key);
  return {static_cast<int>(c.x - kKeyHalfWidth) - 4, static_cast<int>(c.y - kKeyHalfHeight) - 4,
          static_cast<int>(c.x + kKeyHalfWidth) + 5, static_cast<int>(c.y + kKeyHalfHeight) + 7};
}

void FrontPanel::draw_key(std::vector<std::uint32_t>& target, std::size_t key, bool down) const {
  Canvas canvas(target);
  const Point c = key_centre(key);
  canvas.box({c.x, c.y + 1}, kKeyHalfWidth + 2, kKeyHalfHeight + 3, 3, kSlot);
  const double shift = down ? 3 : 0;
  if (!down) {
    canvas.box({c.x, c.y + 2}, kKeyHalfWidth, kKeyHalfHeight, 6, kKeySide);
  }
  const Point top{c.x, c.y - 1.5 + shift};
  const double shade = down ? 0.80 : 1.0;
  canvas.fill(top.x - kKeyHalfWidth, top.y - kKeyHalfHeight, top.x + kKeyHalfWidth, top.y + kKeyHalfHeight,
              [&](Point p) { return box_distance(p, top, kKeyHalfWidth - 0.5, kKeyHalfHeight - 2, 6); },
              [&](Point p) {
                const double t = std::clamp((p.y - top.y) / kKeyHalfHeight * 0.5 + 0.5, 0.0, 1.0);
                const Colour lit = mix({255, 246, 168}, kKeyTop, t);
                return Colour{lit.r * shade, lit.g * shade, lit.b * shade};
              });
}

void FrontPanel::build_segments() {
  constexpr double kHalfWidth = 9;
  constexpr double kHalfHeight = 17;
  constexpr double kSlant = 0.09;
  constexpr double kGap = 2.6;
  constexpr double kThickness = 3.6;
  struct Segment {
    Point from, to;
  };
  constexpr Segment kShape[7] = {
      {{-kHalfWidth + kGap, -kHalfHeight}, {kHalfWidth - kGap, -kHalfHeight}},  // a: the top
      {{kHalfWidth, -kHalfHeight + kGap}, {kHalfWidth, -kGap}},                 // b: top right
      {{kHalfWidth, kGap}, {kHalfWidth, kHalfHeight - kGap}},                   // c: bottom right
      {{-kHalfWidth + kGap, kHalfHeight}, {kHalfWidth - kGap, kHalfHeight}},    // d: the bottom
      {{-kHalfWidth, kGap}, {-kHalfWidth, kHalfHeight - kGap}},                 // e: bottom left
      {{-kHalfWidth, -kHalfHeight + kGap}, {-kHalfWidth, -kGap}},               // f: top left
      {{-kHalfWidth + kGap, 0}, {kHalfWidth - kGap, 0}},                        // g: the middle
  };
  for (int digit = 0; digit < kDigits; ++digit) {
    const Point centre = digit_centre(digit);
    for (int segment = 0; segment < kSegments; ++segment) {
      Point from{kHalfWidth + 5.5, kHalfHeight};  // the point
      Point to = from;
      if (segment < 7) {
        from = kShape[segment].from;
        to = kShape[segment].to;
      }
      const auto slanted = [&](Point p) { return Point{centre.x - 2 + p.x - p.y * kSlant, centre.y + p.y}; };
      from = slanted(from);
      to = slanted(to);
      const double thickness = segment == 7 ? 5.0 : kThickness;
      auto& pixels = segments_[static_cast<std::size_t>(digit)][static_cast<std::size_t>(segment)];
      constexpr double kReach = 11;
      const int x0 = static_cast<int>(std::min(from.x, to.x) - kReach);
      const int x1 = static_cast<int>(std::max(from.x, to.x) + kReach);
      const int y0 = static_cast<int>(std::min(from.y, to.y) - kReach);
      const int y1 = static_cast<int>(std::max(from.y, to.y) + kReach);
      for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
          const double d = line_distance({x + 0.5, y + 0.5}, from, to) - thickness / 2;
          const double core = std::clamp(0.5 - d, 0.0, 1.0);
          const double glow = std::exp(-std::max(d, 0.0) / 3.0) * std::clamp((kReach - 3 - d) / 4.0, 0.0, 1.0);
          if (glow > 0.01) {
            pixels.push_back({static_cast<std::uint32_t>(y * kWidth + x), static_cast<std::uint8_t>(core * 255),
                              static_cast<std::uint8_t>(glow * 80)});
          }
        }
      }
    }
  }
}

void FrontPanel::draw(const Levels& levels, std::span<const bool> held) {
  picture_ = base_;
  for (std::size_t key = 0; key < held.size(); ++key) {
    if (!held[key]) {
      continue;
    }
    const Rect rect = key_rect(key);
    for (int y = rect.top; y < rect.bottom; ++y) {
      const std::size_t row = static_cast<std::size_t>(y) * kWidth;
      std::copy(pressed_.begin() + static_cast<std::ptrdiff_t>(row) + rect.left,
                pressed_.begin() + static_cast<std::ptrdiff_t>(row) + rect.right,
                picture_.begin() + static_cast<std::ptrdiff_t>(row) + rect.left);
    }
  }
  constexpr int kRed = 255;
  constexpr int kGreen = 58;
  constexpr int kBlue = 34;
  for (std::size_t digit = 0; digit < levels.size(); ++digit) {
    for (std::size_t segment = 0; segment < levels[digit].size(); ++segment) {
      const int level = levels[digit][segment];
      if (level == 0) {
        continue;
      }
      for (const Lit& lit : segments_[digit][segment]) {
        const int amount = std::max<int>(lit.core, lit.glow) * level / 255;
        const std::uint32_t old = picture_[lit.at];
        const auto blend = [&](int shift, int colour) {
          const int from = static_cast<int>((old >> shift) & 0xFF);
          return static_cast<std::uint32_t>(from + (std::max(colour, from) - from) * amount / 255) << shift;
        };
        picture_[lit.at] = 0xFF000000u | blend(16, kRed) | blend(8, kGreen) | blend(0, kBlue);
      }
    }
  }
}

} // namespace vitrine::cores::acornsys
