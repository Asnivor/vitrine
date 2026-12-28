// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/handhelds/faces.h"

#include <algorithm>
#include <array>

namespace vitrine::cores::handhelds {
namespace {

struct Box {
  double x;
  double y;
  double width;
  double height;
};
template <class Item>
[[nodiscard]] Box place(const Item& item, const Scale& scale) {
  return {scale.left + item.x * scale.size, scale.top + item.y * scale.size, item.width * scale.size,
          item.height * scale.size};
}
[[nodiscard]] Point middle(const Box& box) { return {box.x + box.width / 2, box.y + box.height / 2}; }

// How high lettering is that fills a box: capitals leave some of its height free.
[[nodiscard]] double text_height(std::string_view text, const Box& box) {
  const double height = box.height * 0.72;
  const double width = Drawing::text_width(text, height);
  return width > box.width ? height * box.width / width : height;
}

// Figures drawn with a few strokes, in tenths of their box.
struct Line {
  Point from;
  Point to;
};
constexpr std::array<Line, 1> kRising = {{{{0, 10}, {10, 0}}}};
constexpr std::array<Line, 1> kFalling = {{{{0, 0}, {10, 10}}}};
constexpr std::array<Line, 3> kSaucer = {{{{3, 3}, {7, 3}}, {{1, 5}, {9, 5}}, {{3, 7}, {7, 7}}}};
constexpr std::array<Line, 4> kRocket = {
    {{{5, 1}, {5, 7}}, {{2, 4.5}, {8, 4.5}}, {{2, 4.5}, {2, 8}}, {{8, 4.5}, {8, 8}}}};
constexpr std::array<Line, 3> kBunker = {{{{1, 4}, {9, 4}}, {{1.5, 4}, {1.5, 8}}, {{8.5, 4}, {8.5, 8}}}};
constexpr std::array<Line, 3> kGun = {{{{5, 2}, {5, 5}}, {{2, 6}, {8, 6}}, {{1, 8}, {9, 8}}}};
constexpr std::array<Line, 6> kHeart = {{{{5, 9}, {1, 4}},
                                         {{1, 4}, {3, 1.5}},
                                         {{3, 1.5}, {5, 4}},
                                         {{5, 4}, {7, 1.5}},
                                         {{7, 1.5}, {9, 4}},
                                         {{9, 4}, {5, 9}}}};
constexpr std::array<Line, 7> kSpade = {{{{5, 1}, {1, 6}},
                                         {{1, 6}, {3, 8}},
                                         {{3, 8}, {5, 6}},
                                         {{5, 6}, {7, 8}},
                                         {{7, 8}, {9, 6}},
                                         {{9, 6}, {5, 1}},
                                         {{5, 6}, {5, 9.5}}}};
constexpr std::array<Line, 4> kDiamond = {
    {{{5, 0.5}, {1.5, 5}}, {{1.5, 5}, {5, 9.5}}, {{5, 9.5}, {8.5, 5}}, {{8.5, 5}, {5, 0.5}}}};
constexpr std::array<Line, 4> kClub = {
    {{{5, 1}, {5, 9}}, {{1, 5.5}, {9, 5.5}}, {{3.5, 2.5}, {6.5, 2.5}}, {{3, 9}, {7, 9}}}};

constexpr std::array<Line, 9> kPlayer = {{{{4.6, 1}, {5.4, 1}},
                                          {{2.4, 2.6}, {7.6, 2.6}},
                                          {{3.6, 4}, {6.4, 4}},
                                          {{4.2, 5.4}, {5.8, 5.4}},
                                          {{2.2, 2.8}, {1.4, 4.8}},
                                          {{7.8, 2.8}, {8.6, 4.8}},
                                          {{4.2, 5.8}, {3.6, 9.4}},
                                          {{5.8, 5.8}, {6.6, 7.4}},
                                          {{6.6, 7.4}, {5.8, 9}}}};

[[nodiscard]] std::span<const Line> strokes_of(Lamp::Shape shape) {
  switch (shape) {
  case Lamp::Shape::Rising:
    return kRising;
  case Lamp::Shape::Falling:
    return kFalling;
  case Lamp::Shape::Saucer:
    return kSaucer;
  case Lamp::Shape::Rocket:
    return kRocket;
  case Lamp::Shape::Bunker:
    return kBunker;
  case Lamp::Shape::Gun:
    return kGun;
  case Lamp::Shape::Heart:
    return kHeart;
  case Lamp::Shape::Spade:
    return kSpade;
  case Lamp::Shape::Diamond:
    return kDiamond;
  case Lamp::Shape::Club:
    return kClub;
  case Lamp::Shape::Player:
    return kPlayer;
  default:
    return {};
  }
}

} // namespace

void draw_face(Drawing& surface, const Face& face) {
  const double width = surface.width();
  const double height = surface.height();
  surface.box(3, 3, width - 6, height - 6, 24, kBlack);
  surface.shaded_box(5, 4, width - 10, height - 11, 22, boards::mix(face.body, kWhite, 0.1), face.body);
  draw_prints(surface, face.prints, face.scale);
  if (!face.title.text.empty()) {
    surface.text(face.title.text, face.title.centre, face.title.height, kWhite, 0.17);
  }
}

void draw_prints(Drawing& surface, std::span<const Print> prints, const Scale& scale) {
  for (const Print& print : prints) {
    const Box box = place(print, scale);
    if (print.shape == Print::Shape::Box) {
      surface.box(box.x, box.y, box.width, box.height, 0, print.colour);
    } else if (print.shape == Print::Shape::Disc) {
      surface.disc(middle(box), std::min(box.width, box.height) / 2, print.colour);
    } else {
      surface.text(print.text, middle(box), text_height(print.text, box), print.colour);
    }
  }
}

void add_lamps(std::vector<Light>& lights, std::span<const Lamp> lamps, const Scale& scale, const Colour& colour,
               const Colour& digits) {
  for (const Lamp& lamp : lamps) {
    const Box box = place(lamp, scale);
    const Point centre = middle(box);
    switch (lamp.shape) {
    case Lamp::Shape::Disc:
      lights.push_back(disc(lamp.grid, lamp.segment, centre.x, centre.y, std::min(box.width, box.height), colour));
      break;
    case Lamp::Shape::Box:
      lights.push_back(bar(lamp.grid, lamp.segment, box.x, box.y, box.width, box.height, colour));
      break;
    case Lamp::Shape::Digit:
    case Lamp::Shape::DigitAndPoint: {
      const double height = std::min(box.height * 0.82, box.width * 1.3);
      add_digit(lights, {lamp.grid, lamp.segment, centre, height, digits, lamp.shape == Lamp::Shape::DigitAndPoint});
      break;
    }
    case Lamp::Shape::Word:
    case Lamp::Shape::Card: {
      Word word{lamp.grid, lamp.segment, lamp.text, centre, text_height(lamp.text, box), colour};
      if (lamp.shape == Lamp::Shape::Card) {
        word.unlit = 0;
      }
      add_word(lights, word);
      break;
    }
    default:
      for (const Line& line : strokes_of(lamp.shape)) {
        const auto inside = [&](Point point) {
          return Point{box.x + point.x * box.width / 10, box.y + point.y * box.height / 10};
        };
        Light light = disc(lamp.grid, lamp.segment, 0, 0, std::min(box.width, box.height) * 0.16, colour);
        light.shape = Light::Shape::Stroke;
        light.at = inside(line.from);
        light.to = inside(line.to);
        lights.push_back(light);
      }
    }
  }
}

} // namespace vitrine::cores::handhelds
