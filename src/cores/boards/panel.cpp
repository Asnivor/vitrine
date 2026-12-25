// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/boards/panel.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace vitrine::cores::boards {

// ---- LightMeter ----

LightMeter::LightMeter(std::size_t digits, int share) : share_(share), lit_(digits), levels_(digits), held_(digits) {}

void LightMeter::collect(std::int64_t now) {
  const auto cycles = static_cast<std::uint32_t>(now - since_);
  since_ = now;
  if (driven_ == 0 || cycles == 0) {
    return;
  }
  for (std::uint32_t digits = chosen_; digits != 0; digits &= digits - 1) {
    const auto digit = static_cast<std::size_t>(std::countr_zero(digits));
    if (digit >= lit_.size()) {
      break;
    }
    for (std::uint32_t segments = driven_; segments != 0; segments &= segments - 1) {
      lit_[digit][static_cast<std::size_t>(std::countr_zero(segments)) % kSegments] += cycles;
    }
  }
}

void LightMeter::end_frame(std::int64_t now, int cycles) {
  collect(now);
  const auto full = static_cast<std::uint32_t>(std::max(1, cycles / share_));
  for (std::size_t digit = 0; digit < lit_.size(); ++digit) {
    for (std::size_t segment = 0; segment < kSegments; ++segment) {
      const bool held = ((held_[digit] >> segment) & 1) != 0;
      const std::uint32_t now_lit = held ? full : std::min(lit_[digit][segment], full);
      const auto target = static_cast<int>(static_cast<std::uint64_t>(now_lit) * 255 / full);
      int level = levels_[digit][segment];
      // Up at once, down over a few frames.
      level = target >= level ? target : level - std::max(1, (level - target) * 5 / 8);
      constexpr int kDark = 4;
      levels_[digit][segment] = static_cast<std::uint8_t>(level < kDark && target == 0 ? 0 : level);
      lit_[digit][segment] = 0;
    }
  }
}

void LightMeter::clear() {
  for (std::size_t digit = 0; digit < lit_.size(); ++digit) {
    lit_[digit].fill(0);
    levels_[digit].fill(0);
    held_[digit] = 0;
  }
  chosen_ = 0;
  driven_ = 0;
}

std::uint32_t LightMeter::visible(std::size_t digit) const {
  constexpr std::uint8_t kSeen = 64;
  std::uint32_t seen = 0;
  for (std::size_t segment = 0; segment < kSegments; ++segment) {
    seen |= levels_[digit][segment] >= kSeen ? 1u << segment : 0u;
  }
  return seen;
}

void LightMeter::sync_state(emu::StateArchive& archive, const char* name) {
  archive.section(name, 1, [&] {
    for (std::size_t digit = 0; digit < lit_.size(); ++digit) {
      archive.sync_array("lit", std::span(lit_[digit]));
      archive.sync_array("levels", std::span(levels_[digit]));
    }
    archive.sync_array("held", std::span(held_));
    archive.sync("chosen", chosen_);
    archive.sync("driven", driven_);
    archive.sync("since", since_);
  });
}

// ---- BoardPanel ----

std::size_t BoardPanel::add_digit(const Digit& digit) {
  digits_.push_back(digit);
  return digits_.size() - 1;
}

std::size_t BoardPanel::add_lamp(const Lamp& lamp) {
  lamps_.push_back(lamp);
  return lamps_.size() - 1;
}

std::size_t BoardPanel::add_key(Key key) {
  keys_.push_back(std::move(key));
  return keys_.size() - 1;
}

std::size_t BoardPanel::add_raster(const Raster& raster) {
  rasters_.push_back(raster);
  return rasters_.size() - 1;
}

void BoardPanel::finish() {
  for (const Raster& raster : rasters_) {
    base_.box(raster.x, raster.y, raster.columns * raster.scale_x, raster.rows * raster.scale_y, 0, raster.paper);
  }
  for (const Lamp& lamp : lamps_) {
    base_.disc({lamp.centre.x + 1.5, lamp.centre.y + 2}, lamp.radius + 1, {16, 18, 18});
    base_.disc(lamp.centre, lamp.radius, mix({40, 40, 40}, lamp.colour, 0.28));
    base_.disc({lamp.centre.x - lamp.radius * 0.3, lamp.centre.y - lamp.radius * 0.35}, lamp.radius * 0.28,
               mix({150, 150, 150}, lamp.colour, 0.4));
  }
  segments_.resize(digits_.size());
  for (std::size_t digit = 0; digit < digits_.size(); ++digit) {
    if (digits_[digit].shape == Shape::Seven) {
      build_seven(digits_[digit], segments_[digit]);
    } else if (digits_[digit].shape == Shape::Fourteen) {
      build_fourteen(digits_[digit], segments_[digit]);
    } else {
      build_sixteen(digits_[digit], segments_[digit]);
    }
  }
  pressed_ = base_;
  for (const Key& key : keys_) {
    draw_key(base_, key, false);
    draw_key(pressed_, key, true);
  }
  for (const Lamp& lamp : lamps_) {
    LitPixels pixels;
    build_stroke(pixels, lamp.centre, lamp.centre, lamp.radius * 2, lamp.radius * 1.6);
    lamp_pixels_.push_back(std::move(pixels));
  }
  picture_ = base_.pixels();
}

void BoardPanel::draw_key(Drawing& target, const Key& key, bool down) const {
  constexpr Colour kGap{20, 20, 22};
  if (key.kind == Key::Kind::Slide) {
    // A slot with a knob at one end of it.
    target.shaded_box(key.x, key.y, key.width, key.height, 3, {92, 94, 98}, {62, 64, 68});
    target.box(key.x + 4, key.y + key.height * 0.22, key.width - 8, key.height * 0.56, 2, kGap);
    const bool lying = key.width >= key.height;
    if (lying) {
      const double half = (key.width - 8) / 2;
      target.shaded_box(key.x + 4 + (down ? half : 0), key.y + key.height * 0.14, half, key.height * 0.72, 2, key.cap,
                        mix(key.cap, kGap, 0.35));
    } else {
      target.box(key.x + 4, key.y + 4, key.width - 8, key.height - 8, 2, kGap);
      const double half = (key.height - 8) / 2;
      target.shaded_box(key.x + 5, key.y + 4 + (down ? 0 : half), key.width - 10, half, 2, key.cap,
                        mix(key.cap, kGap, 0.35));
    }
    return;
  }
  const double sink = down ? 3 : 0;
  target.box(key.x - 2, key.y - 2, key.width + 4, key.height + 6, 5, kGap);
  if (!down) {
    target.box(key.x, key.y + 3, key.width, key.height, 4, mix(key.cap, kGap, 0.45)); // the cap's side
  }
  const double shade = down ? 0.18 : 0.0;
  const Colour top = mix(mix(key.cap, {255, 255, 255}, 0.25), kGap, shade);
  const Colour bottom = mix(key.cap, kGap, shade);
  target.shaded_box(key.x, key.y + sink, key.width, key.height, 4, top, bottom);

  const double centre_x = key.x + key.width / 2;
  const double centre_y = key.y + key.height / 2 + sink;
  double size = key.label_height > 0 ? key.label_height : key.height * 0.42;
  const double widest = key.width * 0.8;
  const double width = Drawing::text_width(key.label, size);
  size = width > widest ? size * widest / width : size;
  const double raise = key.second.empty() ? 0 : key.height * 0.15;
  target.text(key.label, {centre_x, centre_y - raise}, size, key.ink);
  if (!key.second.empty()) {
    double small = key.height * 0.2;
    const double second = Drawing::text_width(key.second, small);
    small = second > widest ? small * widest / second : small;
    target.text(key.second, {centre_x, centre_y + key.height * 0.28}, small, key.ink);
  }
}

void BoardPanel::build_stroke(LitPixels& pixels, Point from, Point to, double thickness, double reach) {
  const int width = base_.width();
  const double edge = thickness / 2 + reach;
  const int x0 = std::max(0, static_cast<int>(std::min(from.x, to.x) - edge));
  const int x1 = std::min(width - 1, static_cast<int>(std::max(from.x, to.x) + edge));
  const int y0 = std::max(0, static_cast<int>(std::min(from.y, to.y) - edge));
  const int y1 = std::min(base_.height() - 1, static_cast<int>(std::max(from.y, to.y) + edge));
  constexpr double kGlow = 0.3;
  for (int y = y0; y <= y1; ++y) {
    for (int x = x0; x <= x1; ++x) {
      const double distance = line_distance({x + 0.5, y + 0.5}, from, to) - thickness / 2;
      const double core = std::clamp(0.5 - distance, 0.0, 1.0);
      const double fall = std::clamp(1.0 - std::max(distance, 0.0) / reach, 0.0, 1.0);
      const double amount = std::max(core, kGlow * fall * fall);
      constexpr double kLeast = 0.012;
      if (amount > kLeast) {
        pixels.push_back({static_cast<std::uint32_t>(y * width + x), static_cast<std::uint8_t>(amount * 255)});
      }
    }
  }
}

namespace {

struct Segment {
  Point from;
  Point to;
};
constexpr double kSlant = 0.09;

} // namespace

void BoardPanel::build_seven(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments) {
  const double tall = digit.height / 2;
  const double wide = digit.height * 0.27;
  const double gap = digit.height * 0.07;
  const double thickness = digit.height * 0.1;
  const std::array<Segment, 8> shape = {{
      {{-wide + gap, -tall}, {wide - gap, -tall}},          // a: the top
      {{wide, -tall + gap}, {wide, -gap}},                  // b: top right
      {{wide, gap}, {wide, tall - gap}},                    // c: bottom right
      {{-wide + gap, tall}, {wide - gap, tall}},            // d: the bottom
      {{-wide, gap}, {-wide, tall - gap}},                  // e: bottom left
      {{-wide, -tall + gap}, {-wide, -gap}},                // f: top left
      {{-wide + gap, 0}, {wide - gap, 0}},                  // g: the middle
      {{wide + gap * 2.4, tall}, {wide + gap * 2.4, tall}}, // the point
  }};
  constexpr std::size_t kPoint = 7;
  const Colour unlit = mix({0, 0, 0}, digit.colour, 0.16);
  for (std::size_t segment = 0; segment < shape.size(); ++segment) {
    const auto slanted = [&](Point point) {
      return Point{digit.centre.x + point.x - point.y * kSlant, digit.centre.y + point.y};
    };
    const double weight = segment == kPoint ? thickness * 1.3 : thickness;
    const Point from = slanted(shape[segment].from);
    const Point to = slanted(shape[segment].to);
    base_.line(from, to, weight, unlit);
    build_stroke(segments[segment], from, to, weight, digit.height * 0.24);
  }
}

//    0000000
//  5A   8   C1
//  5 A  8  C 1
//   666 777
//  4 B  9  D 2
//  4B   9   D2
//    3333333   E
void BoardPanel::build_fourteen(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments) {
  const double tall = digit.height / 2;
  const double wide = digit.height * 0.3;
  const double gap = digit.height * 0.06;
  const double thickness = digit.height * 0.07;
  const Point point{wide + gap * 2, tall};
  constexpr std::size_t kPoint = 14;
  const std::array<Segment, kPoint + 1> shape = {{
      {{-wide + gap, -tall}, {wide - gap, -tall}},
      {{wide, -tall + gap}, {wide, -gap}},
      {{wide, gap}, {wide, tall - gap}},
      {{-wide + gap, tall}, {wide - gap, tall}},
      {{-wide, gap}, {-wide, tall - gap}},
      {{-wide, -tall + gap}, {-wide, -gap}},
      {{-wide + gap, 0}, {-gap, 0}},
      {{gap, 0}, {wide - gap, 0}},
      {{0, -tall + gap}, {0, -gap}},
      {{0, gap}, {0, tall - gap}},
      {{-wide + gap, -tall + gap}, {-gap, -gap}},
      {{-gap, gap}, {-wide + gap, tall - gap}},
      {{wide - gap, -tall + gap}, {gap, -gap}},
      {{gap, gap}, {wide - gap, tall - gap}},
      {point, point},
  }};
  for (std::size_t segment = 0; segment < shape.size(); ++segment) {
    const auto slanted = [&](Point at) { return Point{digit.centre.x + at.x - at.y * kSlant, digit.centre.y + at.y}; };
    build_stroke(segments[segment], slanted(shape[segment].from), slanted(shape[segment].to),
                 segment == kPoint ? thickness * 1.5 : thickness, digit.height * 0.16);
  }
}

// The segments' numbers are the DL1416's order: from the top's left half round to the left side, then the middle.
//
//   000 111
//  7D  A  E2
//  7 D A E 2
//   888 999
//  6 C B F 3
//  6C  B  F3
//   555 444
void BoardPanel::build_sixteen(const Digit& digit, std::array<LitPixels, LightMeter::kSegments>& segments) {
  const double tall = digit.height / 2;
  const double wide = digit.height * 0.3;
  const double gap = digit.height * 0.05;
  const double thickness = digit.height * 0.065;
  const std::array<Segment, LightMeter::kSegments> shape = {{
      {{-wide + gap, -tall}, {-gap, -tall}},
      {{gap, -tall}, {wide - gap, -tall}},
      {{wide, -tall + gap}, {wide, -gap}},
      {{wide, gap}, {wide, tall - gap}},
      {{gap, tall}, {wide - gap, tall}},
      {{-wide + gap, tall}, {-gap, tall}},
      {{-wide, gap}, {-wide, tall - gap}},
      {{-wide, -tall + gap}, {-wide, -gap}},
      {{-wide + gap, 0}, {-gap, 0}},
      {{gap, 0}, {wide - gap, 0}},
      {{0, -tall + gap}, {0, -gap}},
      {{0, gap}, {0, tall - gap}},
      {{-gap, gap}, {-wide + gap, tall - gap}},
      {{-wide + gap, -tall + gap}, {-gap, -gap}},
      {{wide - gap, -tall + gap}, {gap, -gap}},
      {{gap, gap}, {wide - gap, tall - gap}},
  }};
  for (std::size_t segment = 0; segment < shape.size(); ++segment) {
    const auto slanted = [&](Point point) {
      return Point{digit.centre.x + point.x - point.y * kSlant, digit.centre.y + point.y};
    };
    build_stroke(segments[segment], slanted(shape[segment].from), slanted(shape[segment].to), thickness,
                 digit.height * 0.16);
  }
}

void BoardPanel::light(const LitPixels& pixels, const Colour& colour, int level) {
  const int red = static_cast<int>(colour.r);
  const int green = static_cast<int>(colour.g);
  const int blue = static_cast<int>(colour.b);
  for (const Lit& lit : pixels) {
    const int amount = lit.amount * level / 255;
    const std::uint32_t old = picture_[lit.at];
    const auto blend = [&](int shift, int to) {
      const int from = static_cast<int>((old >> shift) & 0xFF);
      return static_cast<std::uint32_t>(from + (std::max(to, from) - from) * amount / 255) << shift;
    };
    picture_[lit.at] = 0xFF000000u | blend(16, red) | blend(8, green) | blend(0, blue);
  }
}

void BoardPanel::draw(const LightMeter& digits, std::span<const std::uint8_t> lamps, const std::vector<bool>& down) {
  picture_ = base_.pixels();
  const std::size_t width = static_cast<std::size_t>(base_.width());
  for (std::size_t index = 0; index < keys_.size() && index < down.size(); ++index) {
    if (!down[index]) {
      continue;
    }
    const Key& key = keys_[index];
    constexpr int kMargin = 4;
    const int left = std::max(0, static_cast<int>(key.x) - kMargin);
    const int right = std::min(base_.width(), static_cast<int>(key.x + key.width) + kMargin + 1);
    const int top = std::max(0, static_cast<int>(key.y) - kMargin);
    const int bottom = std::min(base_.height(), static_cast<int>(key.y + key.height) + kMargin + 3);
    for (int y = top; y < bottom; ++y) {
      const std::size_t row = static_cast<std::size_t>(y) * width;
      std::copy(pressed_.pixels().begin() + static_cast<std::ptrdiff_t>(row) + left,
                pressed_.pixels().begin() + static_cast<std::ptrdiff_t>(row) + right,
                picture_.begin() + static_cast<std::ptrdiff_t>(row) + left);
    }
  }
  for (std::size_t digit = 0; digit < digits_.size(); ++digit) {
    for (std::size_t segment = 0; segment < LightMeter::kSegments; ++segment) {
      const int level = digits.level(digit, segment);
      if (level > 0) {
        light(segments_[digit][segment], digits_[digit].colour, level);
      }
    }
  }
  for (std::size_t lamp = 0; lamp < lamps_.size() && lamp < lamps.size(); ++lamp) {
    if (lamps[lamp] > 0) {
      light(lamp_pixels_[lamp], lamps_[lamp].colour, lamps[lamp]);
    }
  }
}

void BoardPanel::draw_raster(std::size_t index, std::span<const std::uint8_t> dots) {
  const Raster& raster = rasters_[index];
  const std::uint32_t ink = pack(raster.ink);
  const std::uint32_t paper = pack(raster.paper);
  const std::size_t bytes = static_cast<std::size_t>(raster.columns) / 8;
  const std::size_t width = static_cast<std::size_t>(base_.width());
  for (int line = 0; line < raster.rows * raster.scale_y; ++line) {
    const std::size_t from = static_cast<std::size_t>(line / raster.scale_y) * bytes;
    std::uint32_t* to =
        &picture_[static_cast<std::size_t>(raster.y + line) * width + static_cast<std::size_t>(raster.x)];
    for (int column = 0; column < raster.columns; ++column) {
      const std::size_t at = from + static_cast<std::size_t>(column) / 8;
      const bool dot = at < dots.size() && ((dots[at] >> (7 - column % 8)) & 1) != 0;
      to = std::fill_n(to, raster.scale_x, dot ? ink : paper);
    }
  }
}

emu::VideoView BoardPanel::view() const {
  return {picture_.data(), base_.width(), base_.height(), base_.width(), base_.width(), base_.height()};
}

std::vector<emu::OnScreenKeyboard::PictureKey> BoardPanel::picture_keys() const {
  const double width = base_.width();
  const double height = base_.height();
  std::vector<emu::OnScreenKeyboard::PictureKey> list;
  for (const Key& key : keys_) {
    list.push_back({key.control, static_cast<float>(key.x / width), static_cast<float>(key.y / height),
                    static_cast<float>(key.width / width), static_cast<float>(key.height / height)});
  }
  return list;
}

} // namespace vitrine::cores::boards
