// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// The liquid crystal display of a watch or a pocket game: segments of any shape on a pane of glass, dark while a
// voltage lies across them. The shapes come from an SVG drawing, in which a title says what each belongs to.
//
// A vacuum fluorescent display is the same the other way round: its segments shine on dark glass (add_lit_pane).
class LcdGlass {
public:
  using Colour = std::array<std::uint8_t, 3>;

  LcdGlass(int width, int height, const Colour& surround);

  // Puts a pane into the picture. `segment` turns a shape's title into the number of its segment, or a number less
  // than 0 for what is printed on the glass and always there. `paper` is the reflector's colour behind it.
  void add_pane(std::string_view svg, int x, int y, int width, int height, const Colour& paper,
                const std::function<int(std::string_view)>& segment) {
    add(svg, {x, y, width, height}, paper, false, segment);
  }
  // The same for segments that shine in the drawing's colours, whatever is behind them.
  void add_lit_pane(std::string_view svg, int x, int y, int width, int height, const Colour& glass,
                    const std::function<int(std::string_view)>& segment) {
    add(svg, {x, y, width, height}, glass, true, segment);
  }

  struct Place {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
  };
  // Puts a picture of a pane's size behind the pane at `pane` in the paper's place: pixels of 0xFFRRGGBB. Its
  // segments then darken the picture. The case covers what is outside `open`, a part of the whole picture, but no
  // segment: the result is the part that is seen.
  Place set_scenery(const Place& pane, std::span<const std::uint32_t> picture, const Place& open);
  // Whether the scenery is seen; the paper is without it.
  void show_scenery(bool shown);

  // How much of its darkness, or light, a segment has while it is off, out of 255: a real display shows a little.
  void set_ghost(std::uint8_t ghost);

  // Draws the picture with each segment as dark, or as bright, as `darkness` says, 0 to 255. It does nothing when
  // nothing changed.
  void draw(std::span<const std::uint8_t> darkness);

  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return picture_; }
  [[nodiscard]] int width() const { return width_; }
  [[nodiscard]] int height() const { return height_; }

private:
  struct Shape {
    static constexpr std::size_t kPrinted = ~std::size_t{0};
    std::size_t segment = 0; // or kPrinted
    Colour colour{};         // over the paper
    Colour ink{};            // what it lets through
    int x = 0;
    int y = 0;
    int width = 0;
    std::vector<std::uint8_t> cover; // rows of `width`
  };

  void add(std::string_view svg, const Place& place, const Colour& paper, bool lit,
           const std::function<int(std::string_view)>& segment);
  [[nodiscard]] static std::uint32_t blended(std::uint32_t under, const Colour& colour, unsigned amount);
  void paint(std::vector<std::uint32_t>& onto, const Shape& shape, unsigned darkness) const;
  // The same where scenery is behind it, whose colours it lets through as it does the paper's.
  void stain(std::vector<std::uint32_t>& onto, const Shape& shape, unsigned darkness) const;

  int width_;
  int height_;
  std::uint32_t surround_;
  std::vector<std::uint32_t> base_;
  std::vector<std::uint32_t> picture_;
  std::vector<std::uint32_t> scenery_; // the whole picture with every pane's, or empty
  bool scenery_shown_ = true;
  std::vector<Shape> shapes_;
  std::vector<Shape> printed_;
  std::vector<std::uint8_t> drawn_;
  std::uint8_t ghost_ = 0;
  bool stale_ = true;
};

// The liquid takes its time: a segment darkens while it is driven and fades when it isn't.
class LcdResponse {
public:
  // `step` of 255 is how much darker or lighter a segment gets with each update.
  LcdResponse(std::size_t segments, int step) : step_(step), darkness_(segments) {}

  void update(std::size_t segment, bool driven) {
    const int now = darkness_[segment];
    const int next = driven ? now + step_ : now - step_;
    darkness_[segment] = static_cast<std::uint8_t>(next < 0 ? 0 : next > kDark ? kDark : next);
  }
  void clear() { darkness_.assign(darkness_.size(), 0); }
  [[nodiscard]] std::span<const std::uint8_t> darkness() const { return darkness_; }

  void sync_state(emu::StateArchive& archive) { archive.sync_array("darkness", std::span(darkness_)); }

private:
  static constexpr int kDark = 255;
  int step_;
  std::vector<std::uint8_t> darkness_;
};

} // namespace vitrine::devices
