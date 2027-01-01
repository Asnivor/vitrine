// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/lcd_glass/lcd_glass.h"

#include "devices/video/lcd_glass/svg.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kLines = 8;  // looked at for each row of pixels
constexpr int kPart = 256; // of a pixel's width

// How much of each pixel a shape covers.
class Cover {
public:
  // The part of the picture that the shape lies in, inside `width` by `height`.
  Cover(const SvgShape& shape, int width, int height) {
    double left = width;
    double top = height;
    double right = 0;
    double bottom = 0;
    for (const auto& outline : shape.outlines) {
      for (const auto& point : outline) {
        left = std::min(left, point.x);
        right = std::max(right, point.x);
        top = std::min(top, point.y);
        bottom = std::max(bottom, point.y);
      }
    }
    x_ = static_cast<int>(std::floor(std::max(left, 0.0)));
    y_ = static_cast<int>(std::floor(std::max(top, 0.0)));
    width_ = static_cast<int>(std::ceil(std::min(right, static_cast<double>(width)))) - x_;
    height_ = static_cast<int>(std::ceil(std::min(bottom, static_cast<double>(height)))) - y_;
    if (width_ <= 0 || height_ <= 0) {
      width_ = height_ = 0;
      return;
    }
    find_crossings(shape);
    fill(shape.even_odd);
  }

  [[nodiscard]] int x() const { return x_; }
  [[nodiscard]] int y() const { return y_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }
  // Out of kPart times kLines.
  [[nodiscard]] const std::vector<int>& amounts() const { return amounts_; }

private:
  struct Crossing {
    int x = 0; // in parts, from the left of the box
    int direction = 0;
  };

  void find_crossings(const SvgShape& shape) {
    lines_.resize(static_cast<std::size_t>(height_) * kLines);
    for (const auto& outline : shape.outlines) {
      for (std::size_t at = 0; at < outline.size(); ++at) {
        add_edge(outline[at], outline[(at + 1) % outline.size()]);
      }
    }
  }
  void add_edge(const SvgPoint& from, const SvgPoint& to) {
    const bool down = from.y < to.y;
    const SvgPoint& upper = down ? from : to;
    const SvgPoint& lower = down ? to : from;
    // the lines through the middle of each eighth of a row
    const auto line_after = [&](double y) {
      return static_cast<int>(std::ceil(std::clamp((y - y_) * kLines - 0.5, 0.0, 1.0 * height_ * kLines)));
    };
    const int first = line_after(upper.y);
    const int end = line_after(lower.y);
    for (int line = first; line < end; ++line) {
      const double y = y_ + (line + 0.5) / kLines;
      const double x = upper.x + (lower.x - upper.x) * (y - upper.y) / (lower.y - upper.y);
      const double parts = std::clamp((x - x_) * kPart, 0.0, 1.0 * width_ * kPart);
      lines_[static_cast<std::size_t>(line)].push_back({static_cast<int>(std::lround(parts)), down ? 1 : -1});
    }
  }

  void fill(bool even_odd) {
    amounts_.assign(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_), 0);
    for (std::size_t line = 0; line < lines_.size(); ++line) {
      auto& crossings = lines_[line];
      std::ranges::sort(crossings, {}, &Crossing::x);
      const std::size_t row = line / kLines * static_cast<std::size_t>(width_);
      int winding = 0;
      for (std::size_t at = 0; at + 1 < crossings.size(); ++at) {
        winding += crossings[at].direction;
        if (even_odd ? (winding & 1) != 0 : winding != 0) {
          add_span(row, crossings[at].x, crossings[at + 1].x);
        }
      }
    }
  }
  void add_span(std::size_t row, int from, int to) {
    while (from < to) {
      const int pixel = from / kPart;
      const int end = std::min(to, (pixel + 1) * kPart);
      amounts_[row + static_cast<std::size_t>(pixel)] += end - from;
      from = end;
    }
  }

  int x_ = 0;
  int y_ = 0;
  int width_ = 0;
  int height_ = 0;
  std::vector<std::vector<Crossing>> lines_;
  std::vector<int> amounts_;
};

[[nodiscard]] std::uint32_t packed(const LcdGlass::Colour& colour) {
  return 0xFF000000u | std::uint32_t{colour[0]} << 16 | std::uint32_t{colour[1]} << 8 | colour[2];
}

} // namespace

LcdGlass::LcdGlass(int width, int height, const Colour& surround)
    : width_(width), height_(height), surround_(packed(surround)),
      base_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), surround_), picture_(base_) {}

void LcdGlass::add(std::string_view svg, const Place& place, const Colour& paper, bool lit,
                   const std::function<int(std::string_view)>& segment) {
  const auto& [x, y, width, height] = place;
  for (int row = 0; row < height; ++row) {
    const auto start = base_.begin() + static_cast<std::ptrdiff_t>(y + row) * width_ + x;
    std::fill(start, start + width, packed(paper));
  }
  for (const SvgShape& drawn : read_svg(svg, width, height)) {
    const Cover cover(drawn, width, height);
    if (cover.width() == 0) {
      continue;
    }
    Shape shape;
    shape.x = x + cover.x();
    shape.y = y + cover.y();
    shape.width = cover.width();
    shape.ink = drawn.colour;
    for (std::size_t part = 0; part < shape.colour.size(); ++part) { // the light goes through to the paper and back
      shape.colour[part] = lit ? drawn.colour[part] : static_cast<std::uint8_t>(drawn.colour[part] * paper[part] / 255);
    }
    shape.cover.reserve(cover.amounts().size());
    for (const int amount : cover.amounts()) {
      shape.cover.push_back(static_cast<std::uint8_t>(amount * drawn.alpha / (kPart * kLines)));
    }
    if (const int number = segment(drawn.title); number >= 0) {
      shape.segment = static_cast<std::size_t>(number);
      shapes_.push_back(std::move(shape));
    } else {
      paint(base_, shape, 255);
      shape.segment = Shape::kPrinted;
      printed_.push_back(std::move(shape));
    }
  }
  stale_ = true;
}

LcdGlass::Place LcdGlass::set_scenery(const Place& pane, std::span<const std::uint32_t> picture, const Place& open) {
  const auto& [x, y, width, height] = pane;
  if (scenery_.empty()) {
    scenery_ = base_;
  }
  for (int row = 0; row < height; ++row) {
    const auto line = picture.subspan(static_cast<std::size_t>(row) * static_cast<std::size_t>(width),
                                      static_cast<std::size_t>(width));
    std::ranges::copy(line, scenery_.begin() + static_cast<std::ptrdiff_t>(y + row) * width_ + x);
  }
  const auto is_here = [&](const Shape& shape) {
    return shape.x >= x && shape.x < x + width && shape.y >= y && shape.y < y + height;
  };
  for (const Shape& shape : printed_) {
    if (is_here(shape)) {
      stain(scenery_, shape, 255);
    }
  }
  int left = open.x;
  int top = open.y;
  int right = open.x + open.width;
  int bottom = open.y + open.height;
  for (const Shape& shape : shapes_) {
    if (is_here(shape)) {
      left = std::min(left, shape.x);
      top = std::min(top, shape.y);
      right = std::max(right, shape.x + shape.width);
      bottom = std::max(bottom, shape.y + static_cast<int>(shape.cover.size()) / shape.width);
    }
  }
  for (int row = y; row < y + height; ++row) {
    for (int column = x; column < x + width; ++column) {
      if (row < top || row >= bottom || column < left || column >= right) {
        scenery_[static_cast<std::size_t>(row) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(column)] =
            surround_;
      }
    }
  }
  stale_ = true;
  return {left, top, right - left, bottom - top};
}

void LcdGlass::show_scenery(bool shown) {
  stale_ = stale_ || shown != scenery_shown_;
  scenery_shown_ = shown;
}

void LcdGlass::set_ghost(std::uint8_t ghost) {
  stale_ = stale_ || ghost != ghost_;
  ghost_ = ghost;
}

void LcdGlass::draw(std::span<const std::uint8_t> darkness) {
  if (!stale_ && std::ranges::equal(darkness, drawn_)) {
    return;
  }
  stale_ = false;
  drawn_.assign(darkness.begin(), darkness.end());
  const bool scenery = scenery_shown_ && !scenery_.empty();
  std::ranges::copy(scenery ? scenery_ : base_, picture_.begin());
  for (const Shape& shape : shapes_) {
    const unsigned dark = shape.segment < darkness.size() ? darkness[shape.segment] : 0u;
    if (const unsigned amount = ghost_ + dark * (255u - ghost_) / 255; amount != 0) {
      if (scenery) {
        stain(picture_, shape, amount);
      } else {
        paint(picture_, shape, amount);
      }
    }
  }
}

std::uint32_t LcdGlass::blended(std::uint32_t under, const Colour& colour, unsigned amount) {
  std::uint32_t result = 0xFF;
  for (std::size_t part = 0; part < colour.size(); ++part) {
    const std::uint32_t old = (under >> (16 - 8 * part)) & 0xFF;
    result = result << 8 | (old * (255 - amount) + colour[part] * amount + 127) / 255;
  }
  return result;
}

void LcdGlass::paint(std::vector<std::uint32_t>& onto, const Shape& shape, unsigned darkness) const {
  std::size_t at = 0;
  for (int y = shape.y; at < shape.cover.size(); ++y) {
    std::uint32_t* pixel = onto.data() + static_cast<std::ptrdiff_t>(y) * width_ + shape.x;
    for (int x = 0; x < shape.width; ++x, ++at, ++pixel) {
      if (const unsigned amount = shape.cover[at] * darkness / 255; amount != 0) {
        *pixel = blended(*pixel, shape.colour, amount);
      }
    }
  }
}

void LcdGlass::stain(std::vector<std::uint32_t>& onto, const Shape& shape, unsigned darkness) const {
  std::size_t at = 0;
  for (int y = shape.y; at < shape.cover.size(); ++y) {
    std::uint32_t* pixel = onto.data() + static_cast<std::ptrdiff_t>(y) * width_ + shape.x;
    for (int x = 0; x < shape.width; ++x, ++at, ++pixel) {
      if (const unsigned amount = shape.cover[at] * darkness / 255; amount != 0) {
        Colour through{};
        for (std::size_t part = 0; part < through.size(); ++part) {
          through[part] = static_cast<std::uint8_t>(((*pixel >> (16 - 8 * part)) & 0xFF) * shape.ink[part] / 255);
        }
        *pixel = blended(*pixel, through, amount);
      }
    }
  }
}

} // namespace vitrine::devices
