// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/handhelds/panel.h"

#include <algorithm>
#include <cmath>

namespace vitrine::cores::handhelds {
namespace {

constexpr Colour kShade{16, 16, 18};
constexpr Colour kShine{255, 255, 255};
constexpr double kSlant = 0.09; // of a digit

[[nodiscard]] double distance_between(Point a, Point b) { return boards::line_distance(a, b, b); }

// How far a point is from a light's edge, less than 0 inside it.
[[nodiscard]] double light_distance(const Light& light, Point point) {
  switch (light.shape) {
  case Light::Shape::Disc:
    return distance_between(point, light.at) - light.width / 2;
  case Light::Shape::Box:
    return boards::box_distance(point, light.at, light.width / 2, light.height / 2, light.corner);
  case Light::Shape::Stroke:
    return boards::line_distance(point, light.at, light.to) - light.width / 2;
  case Light::Shape::Sector: {
    const double radius = distance_between(point, light.at);
    const double right = light.to.x > light.at.x ? 1 : -1;
    const double down = light.to.y > light.at.y ? 1 : -1;
    const double ring = std::max(radius - light.width / 2, light.height / 2 - radius);
    const double sides = std::max(light.corner - (point.x - light.at.x) * right, //
                                  light.corner - (point.y - light.at.y) * down);
    return std::max(ring, sides);
  }
  }
  return 1;
}

struct Extent {
  Point top_left;
  Point bottom_right;
};
[[nodiscard]] Extent light_extent(const Light& light) {
  const Point other = light.shape == Light::Shape::Stroke ? light.to : light.at;
  const double wide = light.width / 2;
  const double high = light.shape == Light::Shape::Box ? light.height / 2 : wide;
  return {{std::min(light.at.x, other.x) - wide, std::min(light.at.y, other.y) - high},
          {std::max(light.at.x, other.x) + wide, std::max(light.at.y, other.y) + high}};
}
// How far a light shines beyond its edge.
[[nodiscard]] double light_reach(const Light& light) {
  constexpr double kLeast = 4;
  constexpr double kMost = 26;
  const double narrow = light.shape == Light::Shape::Box ? std::min(light.width, light.height) : light.width;
  return std::clamp(narrow * 0.8, kLeast, kMost);
}

void draw_unlit(Drawing& surface, std::span<const Light> lights) {
  for (const Light& light : lights) {
    if (light.unlit <= 0) {
      continue;
    }
    const Extent extent = light_extent(light);
    const Colour off = boards::mix(kShade, light.colour, light.unlit);
    surface.fill(
        extent.top_left, extent.bottom_right, [&](Point point) { return light_distance(light, point); },
        [&](Point /*point*/) { return off; });
  }
}

void label(Drawing& surface, const std::string& text, Point centre, double room, double height, const Colour& ink) {
  const double width = Drawing::text_width(text, height);
  surface.text(text, centre, width > room ? height * room / width : height, ink);
}

void draw_button(Drawing& surface, const Button& button, bool down) {
  if (button.look == Button::Look::Bare) {
    return;
  }
  const Point centre{button.x + button.width / 2, button.y + button.height / 2};
  const double sink = down ? 2 : 0;
  const Colour cap = down ? boards::mix(button.cap, kShade, 0.22) : button.cap;
  const Colour side = boards::mix(button.cap, kShade, 0.5);
  if (button.look == Button::Look::Round) {
    const double radius = std::min(button.width, button.height) / 2 - 3;
    surface.disc({centre.x, centre.y + 1}, radius + 3, kShade);
    surface.disc({centre.x, centre.y + 2}, radius, side);
    surface.disc({centre.x, centre.y - 1 + sink}, radius, cap);
    surface.disc({centre.x, centre.y - 1 + sink}, radius * 0.8, boards::mix(cap, kShine, 0.1));
  } else {
    surface.box(button.x, button.y, button.width, button.height + 2, 6, kShade);
    surface.box(button.x + 2, button.y + 4, button.width - 4, button.height - 4, 5, side);
    surface.shaded_box(button.x + 2, button.y + 2 + sink, button.width - 4, button.height - 7, 5,
                       boards::mix(cap, kShine, 0.18), cap);
  }
  const double room = button.width * 0.78;
  const auto fold = button.label.find('\n');
  if (fold == std::string::npos) {
    label(surface, button.label, {centre.x, centre.y - 1 + sink}, room, button.height * 0.36, button.ink);
  } else {
    const double apart = button.height * 0.18;
    const double height = button.height * 0.22;
    label(surface, button.label.substr(0, fold), {centre.x, centre.y - 1 + sink - apart}, room, height, button.ink);
    label(surface, button.label.substr(fold + 1), {centre.x, centre.y - 1 + sink + apart}, room, height, button.ink);
  }
}

void draw_switch(Drawing& surface, const Switch& item, std::size_t stand) {
  const bool across = item.width > item.height;
  const double count = static_cast<double>(item.positions.size());
  surface.box(item.x, item.y, item.width, item.height, 3, kShade);
  const double length = (across ? item.width : item.height) / count;
  const double at = length * static_cast<double>(stand);
  const double x = item.x + (across ? at : 0) + 1.5;
  const double y = item.y + (across ? 0 : at) + 1.5;
  const double width = (across ? length : item.width) - 3;
  const double height = (across ? item.height : length) - 3;
  surface.shaded_box(x, y, width, height, 2, boards::mix(item.knob, kShine, 0.25), boards::mix(item.knob, kShade, 0.2));
  const Colour groove = boards::mix(item.knob, kShade, 0.55);
  if (across) {
    surface.line({x + width / 2, y + 3}, {x + width / 2, y + height - 3}, 1.6, groove);
  } else {
    surface.line({x + 3, y + height / 2}, {x + width - 3, y + height / 2}, 1.6, groove);
  }
}

void draw_switch_labels(Drawing& surface, const Switch& item) {
  const bool across = item.width > item.height;
  const double length = (across ? item.width : item.height) / static_cast<double>(item.positions.size());
  constexpr double kHeight = 11;
  for (std::size_t index = 0; index < item.positions.size(); ++index) {
    const double at = length * (static_cast<double>(index) + 0.5);
    const std::string& text = item.positions[index].label;
    if (across) {
      label(surface, text, {item.x + at, item.y - kHeight}, length * 0.95, kHeight, item.ink);
    } else {
      const double width = Drawing::text_width(text, kHeight);
      surface.text(text, {item.x + item.width + 7 + width / 2, item.y + at}, kHeight, item.ink);
    }
  }
}

} // namespace

void add_word(std::vector<Light>& lights, const Word& word) {
  for (const Drawing::Stroke& stroke : Drawing::text_strokes(word.text, word.centre, word.height)) {
    Light light;
    light.grid = word.grid;
    light.segment = word.segment;
    light.shape = Light::Shape::Stroke;
    light.at = stroke.from;
    light.to = stroke.to;
    light.width = word.height * word.weight;
    light.colour = word.colour;
    light.unlit = word.unlit;
    lights.push_back(light);
  }
}

namespace {

struct Bar {
  Point from; // from the middle of the digit
  Point to;
  double thickness = 0.1; // in the digit's height
};
void add_bars(std::vector<Light>& lights, const Digit& digit, std::span<const Bar> bars) {
  int segment = digit.segment;
  for (const Bar& bar : bars) {
    const auto slanted = [&](Point point) {
      return Point{digit.centre.x + point.x - point.y * kSlant, digit.centre.y + point.y};
    };
    Light light;
    light.grid = digit.grid;
    light.segment = segment++;
    light.shape = Light::Shape::Stroke;
    light.at = slanted(bar.from);
    light.to = slanted(bar.to);
    light.width = digit.height * bar.thickness;
    light.colour = digit.colour;
    light.unlit = 0.12;
    lights.push_back(light);
  }
}

} // namespace

void add_digit(std::vector<Light>& lights, const Digit& digit) {
  const double tall = digit.height / 2;
  const double wide = digit.height * 0.27;
  const double gap = digit.height * 0.07;
  const std::array<Bar, 8> bars = {{
      {{-wide + gap, -tall}, {wide - gap, -tall}},
      {{wide, -tall + gap}, {wide, -gap}},
      {{wide, gap}, {wide, tall - gap}},
      {{-wide + gap, tall}, {wide - gap, tall}},
      {{-wide, gap}, {-wide, tall - gap}},
      {{-wide, -tall + gap}, {-wide, -gap}},
      {{-wide + gap, 0}, {wide - gap, 0}},
      {{wide + gap * 2.4, tall}, {wide + gap * 2.4, tall}, 0.13},
  }};
  add_bars(lights, digit, std::span(bars).first(digit.point ? 8 : 7));
}

void add_letter(std::vector<Light>& lights, const Digit& digit) {
  const double tall = digit.height / 2;
  const double wide = digit.height * 0.32;
  const double gap = digit.height * 0.06;
  constexpr double kThin = 0.07;
  const std::array<Bar, 14> bars = {{
      {{-wide + gap, -tall}, {wide - gap, -tall}, kThin},
      {{wide, -tall + gap}, {wide, -gap}, kThin},
      {{wide, gap}, {wide, tall - gap}, kThin},
      {{-wide + gap, tall}, {wide - gap, tall}, kThin},
      {{-wide, gap}, {-wide, tall - gap}, kThin},
      {{-wide, -tall + gap}, {-wide, -gap}, kThin},
      {{-wide + gap, 0}, {-gap, 0}, kThin},
      {{gap, 0}, {wide - gap, 0}, kThin},
      {{0, -tall + gap * 1.6}, {0, -gap}, kThin},
      {{0, gap}, {0, tall - gap * 1.6}, kThin},
      {{-gap, gap * 1.6}, {-wide + gap * 1.5, tall - gap * 1.7}, kThin},
      {{-wide + gap * 1.5, -tall + gap * 1.7}, {-gap, -gap * 1.6}, kThin},
      {{gap, -gap * 1.6}, {wide - gap * 1.5, -tall + gap * 1.7}, kThin},
      {{gap, gap * 1.6}, {wide - gap * 1.5, tall - gap * 1.7}, kThin},
  }};
  add_bars(lights, digit, bars);
}

void Panel::finish(std::span<const Light> lights, std::span<const Button> buttons, std::span<const Switch> switches) {
  for (const Switch& item : switches) {
    if (item.labels) {
      draw_switch_labels(base_, item);
    }
    draw_switch(base_, item, 0);
  }
  for (const Button& button : buttons) {
    draw_button(base_, button, false);
  }
  draw_unlit(base_, lights);
  for (const Light& light : lights) {
    add_light(light);
  }
  // Drawn again where they aren't at rest.
  constexpr double kRim = 4;
  for (const Button& button : buttons) {
    Drawing other = base_;
    draw_button(other, button, true);
    pressed_.push_back(button.look == Button::Look::Bare ? Patch{}
                                                         : cut(other, button.x - kRim, button.y - kRim,
                                                               button.width + kRim * 2, button.height + kRim * 2));
  }
  for (const Switch& item : switches) {
    std::vector<Patch> stands;
    for (std::size_t stand = 0; stand < item.positions.size(); ++stand) {
      Drawing other = base_;
      draw_switch(other, item, stand);
      stands.push_back(cut(other, item.x - 1, item.y - 1, item.width + 2, item.height + 2));
    }
    positions_.push_back(std::move(stands));
  }

  const double width = base_.width();
  const double height = base_.height();
  const auto add_place = [&](const std::string& control, double x, double y, double wide, double high) {
    places_.push_back({control, static_cast<float>(x / width), static_cast<float>(y / height),
                       static_cast<float>(wide / width), static_cast<float>(high / height)});
  };
  // the first place under the pointer counts, and the switches are the smallest
  for (const Switch& item : switches) {
    add_place(item.control, item.x - kRim, item.y - kRim, item.width + kRim * 2, item.height + kRim * 2);
  }
  for (const Button& button : buttons) {
    add_place(button.control, button.x, button.y, button.width, button.height);
  }
  // The eye tells a light that is on for a tenth of the time from one that is on for a fifth, but both look bright.
  for (std::size_t level = 0; level < seen_.size(); ++level) {
    seen_[level] = static_cast<int>(std::sqrt(static_cast<double>(level) * 255.0) + 0.5);
  }
  picture_ = base_.pixels();
}

void Panel::add_light(const Light& light) {
  Glow glow;
  glow.grid = static_cast<std::size_t>(light.grid);
  glow.segment = static_cast<std::size_t>(light.segment);
  glow.colour = {static_cast<int>(light.colour.r), static_cast<int>(light.colour.g), static_cast<int>(light.colour.b)};
  glow.ink = light.ink;
  const Extent extent = light_extent(light);
  const double reach = light_reach(light);
  const int x0 = std::max(0, static_cast<int>(extent.top_left.x - reach));
  const int y0 = std::max(0, static_cast<int>(extent.top_left.y - reach));
  const int x1 = std::min(base_.width() - 1, static_cast<int>(extent.bottom_right.x + reach));
  const int y1 = std::min(base_.height() - 1, static_cast<int>(extent.bottom_right.y + reach));
  constexpr double kHalo = 0.3;
  constexpr double kLeast = 0.012;
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const double distance = light_distance(light, {x + 0.5, y + 0.5});
      const double core = std::clamp(0.5 - distance, 0.0, 1.0);
      const double fall = std::clamp(1.0 - std::max(distance, 0.0) / reach, 0.0, 1.0);
      const double amount = light.ink ? core : std::max(core, kHalo * fall * fall);
      if (amount > kLeast) {
        glow.pixels.push_back(
            {static_cast<std::uint32_t>(y * base_.width() + x), static_cast<std::uint8_t>(amount * 255)});
      }
    }
  }
  glows_.push_back(std::move(glow));
}

Panel::Patch Panel::cut(const Drawing& from, double x, double y, double width, double height) {
  Patch patch;
  patch.x = std::max(0, static_cast<int>(x));
  patch.y = std::max(0, static_cast<int>(y));
  patch.width = std::min(from.width(), static_cast<int>(x + width) + 1) - patch.x;
  patch.height = std::min(from.height(), static_cast<int>(y + height) + 1) - patch.y;
  for (int line = 0; line < patch.height; ++line) {
    const auto row = from.pixels().begin() + static_cast<std::ptrdiff_t>(patch.y + line) * from.width() + patch.x;
    patch.pixels.insert(patch.pixels.end(), row, row + patch.width);
  }
  return patch;
}

void Panel::paste(const Patch& patch) {
  for (int line = 0; line < patch.height; ++line) {
    const auto from = patch.pixels.begin() + static_cast<std::ptrdiff_t>(line) * patch.width;
    std::copy(from, from + patch.width,
              picture_.begin() + static_cast<std::ptrdiff_t>(patch.y + line) * base_.width() + patch.x);
  }
}

void Panel::draw(const LightMeter& meter, std::span<const bool> down, std::span<const std::size_t> stand) {
  std::copy(base_.pixels().begin(), base_.pixels().end(), picture_.begin());
  for (std::size_t button = 0; button < pressed_.size() && button < down.size(); ++button) {
    if (down[button]) {
      paste(pressed_[button]);
    }
  }
  for (std::size_t item = 0; item < positions_.size() && item < stand.size(); ++item) {
    paste(positions_[item][stand[item]]);
  }
  for (const Glow& glow : glows_) {
    const int level = seen_[meter.level(glow.grid, glow.segment)];
    if (level == 0) {
      continue;
    }
    for (const Lit& lit : glow.pixels) {
      const int amount = lit.amount * level / 255;
      const std::uint32_t old = picture_[lit.at];
      const auto blend = [&](int shift, int to) {
        const int from = static_cast<int>((old >> shift) & 0xFF);
        const int towards = glow.ink ? to : std::max(to, from); // light only adds to what is there
        return static_cast<std::uint32_t>(from + (towards - from) * amount / 255) << shift;
      };
      picture_[lit.at] = 0xFF000000u | blend(16, glow.colour[0]) | blend(8, glow.colour[1]) | blend(0, glow.colour[2]);
    }
  }
}

emu::VideoView Panel::view() const {
  return {picture_.data(), base_.width(), base_.height(), base_.width(), base_.width(), base_.height()};
}

} // namespace vitrine::cores::handhelds
