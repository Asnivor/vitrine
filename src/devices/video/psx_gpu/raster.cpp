// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The choice of a triangle's first corner, the direction of a line, the wrap of a drawing position and the drawing
// times are Mednafen's, Copyright (C) Mednafen Team.
// Derived from: beetle-psx-libretro 942961947767fb672464ee785516cb47fbfe1af5
//   mednafen/psx/{gpu.c,gpu_polygon.c,gpu_line.c,gpu_sprite.c}, GPL-2.0-or-later
// See licenses/Mednafen-psx-GPL-2.0-or-later.txt.
#include "devices/video/psx_gpu/psx_gpu.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::devices {
namespace {

constexpr int kDither[4][4] = {
    {-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};

int coordinate(unsigned value) {
  return static_cast<int>((value & 2047) ^ 1024) - 1024;
}

// A drawing position has eleven bits: a shape that leaves the drawing area on one side comes back on the other.
int wrapped(int position) { return coordinate(static_cast<unsigned>(position)); }

// Drawing takes so many ticks of twice the CPU's clock (33.8688 MHz); the GPU counts its own, of about 53.7 MHz.
unsigned drawing_time(unsigned ticks) { return ticks * 4 / 5; }

int blend(unsigned mode, int back, int front) {
  switch (mode) {
  case 0:
    return (back + front) / 2;
  case 1:
    return std::min(31, back + front);
  case 2:
    return std::max(0, back - front);
  default:
    return std::min(31, back + front / 4);
  }
}

} // namespace

void PsxGpu::invalidate() {
  for (auto& entry : texture_cache_) {
    entry.tag = 0xffffffff;
  }
}

void PsxGpu::load_palette() {
  // Snapshot the complete palette before the first pixel, even when the
  // destination overlaps it. Drawing from a smaller palette can reuse the
  // first sixteen entries of a 256-colour load (gpu/clut-cache).
  const unsigned depth = (settings_[kPage] >> 7) & 3;
  const unsigned count = depth == 0 ? 16 : 256;
  if (depth >= 2 || (cached_palette_ == palette_ && colour_count_ >= count)) {
    return;
  }
  colour_count_ = count;
  cached_palette_ = palette_;
  for (unsigned i = 0; i < count; ++i) {
    colours_[i] = vram_[address((palette_ & 63) * 16 + i, palette_ >> 6)];
  }
}

PsxGpu::Sampler PsxGpu::sampler() const {
  // E2 replaces selected groups of eight texels, including across page wrap.
  const auto window = settings_[kWindow];
  const auto replaced = [window](unsigned shift) { return ((window >> shift) & 31) << 3; };
  const unsigned page = settings_[kPage];
  Sampler result;
  result.keep_x = ~replaced(0) & 255;
  result.keep_y = ~replaced(5) & 255;
  result.put_x = replaced(10) & replaced(0);
  result.put_y = replaced(15) & replaced(5);
  result.depth = std::min(2u, (page >> 7) & 3);
  result.left = (page & 15) * 64;
  result.top = (page & 16) * 16;
  return result;
}

inline std::uint16_t PsxGpu::texture(const Sampler& from, int u, int v) {
  const unsigned x = (static_cast<unsigned>(u) & from.keep_x) | from.put_x;
  const unsigned y = (static_cast<unsigned>(v) & from.keep_y) | from.put_y;
  const unsigned column = x >> (2 - from.depth);
  const auto source = address(from.left + column, from.top + y);

  // Each eight-byte entry spans four halfwords. Direct colour uses eight
  // entries per row, indexed colour four (psx-spx Cache entries).
  const unsigned stride = from.depth == 2 ? 8 : 4;
  auto& entry = texture_cache_[(y * stride + ((column / 4) & (stride - 1))) & 255];
  if (entry.tag != (source & ~3u)) {
    entry.tag = source & ~3u;
    std::copy_n(vram_.data() + entry.tag, 4, entry.data.data());
  }
  const auto packed = entry.data[source & 3];
  if (from.depth == 2) {
    return packed;
  }
  const unsigned index = from.depth == 0 ? (packed >> ((x & 3) * 4)) & 15u : (packed >> ((x & 1) * 8)) & 255u;
  return colours_[index];
}

PsxGpu::Vertex PsxGpu::vertex(unsigned position, unsigned colour, unsigned uv) const {
  Vertex result;
  result.x = coordinate(position) + coordinate(settings_[kOffset]);
  result.y = coordinate(position >> 16) + coordinate(settings_[kOffset] >> 11);
  for (unsigned i = 0; i < 3; ++i) {
    result.attributes[i] = static_cast<int>((colour >> (8 * i)) & 255);
  }
  result.attributes[3] = static_cast<int>(uv & 255);
  result.attributes[4] = static_cast<int>((uv >> 8) & 255);
  return result;
}

bool PsxGpu::visible(int x, int y) const {
  const auto left = static_cast<int>(settings_[kTopLeft] & 1023);
  const auto top = static_cast<int>(settings_[kTopLeft] >> 10);
  const auto right = static_cast<int>(settings_[kBottomRight] & 1023);
  const auto bottom = static_cast<int>(settings_[kBottomRight] >> 10);
  if (x < left || x > right || y < top || y > bottom) {
    return false;
  }
  return writable_line(static_cast<unsigned>(y));
}

PsxGpu::Style PsxGpu::style() const {
  Style result;
  const unsigned group = command_ >> 5;
  const unsigned page = settings_[kPage];
  result.textured = (command_ & 4) != 0 && group != kLine;
  result.raw = result.textured && (command_ & 1) != 0;
  result.transparent = (command_ & 2) != 0;
  const bool shaded = (command_ & 16) != 0 || (result.textured && !result.raw);
  result.dither = (page & 0x200) != 0 && !result.raw && (group == kLine || (group == kPolygon && shaded));
  result.blend = (page >> 5) & 3;
  return result;
}

// Some pixels side by side. What kind of drawing it is, is settled outside the loop.
template <bool kTextured, bool kRaw, bool kTransparent, bool kDithered>
void PsxGpu::draw_span(const Style& style, const Sampler& from, int y, int begin, int end, Attributes values,
                       const Attributes& steps) {
  const unsigned row = address(0, static_cast<unsigned>(y));
  const bool keeps_marked = (settings_[kMask] & 2) != 0;
  const unsigned marks = (settings_[kMask] & 1) << 15;
  const auto at = [&values](unsigned index) { return static_cast<int>(values[index] >> 12); };
  const auto next = [&] {
    for (unsigned i = kRaw ? 3 : 0; i < (kTextured ? 5u : 3u); ++i) {
      values[i] += steps[i];
    }
  };
  for (int x = begin; x < end; ++x, next()) {
    const unsigned texel = kTextured ? texture(from, at(3), at(4)) : 0;
    if (kTextured && texel == 0) {
      continue; // 8000h is opaque black or a blend source, 0000h is transparent.
    }
    std::uint16_t& destination = vram_[row | (static_cast<unsigned>(x) & 1023)];
    unsigned colour = texel & 0x7fff;
    if constexpr (!kRaw) {
      colour = 0;
      const int dither = kDithered ? kDither[y & 3][x & 3] : 0;
      for (unsigned shift = 0, i = 0; i < 3; ++i, shift += 5) {
        const int light = at(i) & 255;
        const int intensity = kTextured ? (static_cast<int>((texel >> shift) & 31) * light) >> 4 : light;
        colour |= static_cast<unsigned>(std::clamp((intensity + dither) >> 3, 0, 31)) << shift;
      }
    }
    if (kTransparent && (!kTextured || (texel & 0x8000) != 0)) {
      const unsigned back = destination;
      const unsigned front = colour;
      colour = 0;
      for (unsigned shift = 0; shift < 15; shift += 5) {
        colour |= static_cast<unsigned>(blend(style.blend, static_cast<int>((back >> shift) & 31),
                                              static_cast<int>((front >> shift) & 31)))
                  << shift;
      }
    }
    if (!keeps_marked || (destination & 0x8000) == 0) {
      destination = static_cast<std::uint16_t>(colour | (texel & 0x8000) | marks);
    }
  }
}

PsxGpu::Span PsxGpu::span_for(const Style& style) {
  const auto pick = [&]<bool kTextured, bool kRaw>() -> Span {
    if (style.transparent) {
      return style.dither ? &PsxGpu::draw_span<kTextured, kRaw, true, true>
                          : &PsxGpu::draw_span<kTextured, kRaw, true, false>;
    }
    return style.dither ? &PsxGpu::draw_span<kTextured, kRaw, false, true>
                        : &PsxGpu::draw_span<kTextured, kRaw, false, false>;
  };
  return !style.textured ? pick.operator()<false, false>()
         : style.raw     ? pick.operator()<true, true>()
                         : pick.operator()<true, false>();
}

void PsxGpu::rectangle() {
  constexpr int kSizes[] = {0, 1, 8, 16};
  const auto size = kSizes[(command_ >> 3) & 3];
  const bool textured = (command_ & 4) != 0;
  const auto uv = textured ? packet_[2] : 0;
  palette_ = uv >> 16;
  if (textured) {
    load_palette();
  }
  auto first = vertex(packet_[1], packet_[0], uv);
  first.x = wrapped(first.x);
  first.y = wrapped(first.y);
  const auto dimensions = packet_[textured ? 3 : 2];
  const int width = size != 0 ? size : static_cast<int>(dimensions & 1023);
  const int height = size != 0 ? size : static_cast<int>((dimensions >> 16) & 511);
  const int dx = !early_ && (settings_[kPage] & 0x1000) != 0 ? -1 : 1;
  const int dy = !early_ && (settings_[kPage] & 0x2000) != 0 ? -1 : 1;
  // A reversed sprite starts at the odd texel of a pair. With U=0,
  // gpu/texture-flip shows texels 1, 0, 255, 254 in that order.
  const int start_u = first.attributes[3] | (dx < 0 ? 1 : 0);
  const auto look = style();
  const auto from = sampler();
  const auto draw = span_for(look);
  const int begin = std::max(first.x, static_cast<int>(settings_[kTopLeft] & 1023));
  const int end = std::min(first.x + width, static_cast<int>(settings_[kBottomRight] & 1023) + 1);
  Attributes values{}, steps{};
  for (unsigned i = 0; i < 3; ++i) {
    values[i] = first.attributes[i] * 4096;
  }
  values[3] = (start_u + (begin - first.x) * dx) * 4096;
  steps[3] = dx * 4096;
  for (int y = 0; y < height; ++y) {
    values[4] = (first.attributes[4] + y * dy) * 4096;
    if (begin < end && visible(begin, first.y + y)) {
      (this->*draw)(look, from, first.y + y, begin, end, values, steps);
    }
  }
  const unsigned pixels = static_cast<unsigned>(width * height);
  busy_ = 16 + drawing_time(reads_back(look) ? pixels * 3 / 2 : pixels);
}

void PsxGpu::line() {
  const bool gouraud = (command_ & 16) != 0;
  auto first = vertex(packet_[1], packet_[0], 0);
  auto last = vertex(packet_[gouraud ? 3 : 2], packet_[gouraud ? 2 : 0], 0);
  // Straight up and down too, but not a dot: it decides how the shades round.
  if (first.x > last.x || (first.x == last.x && first.y != last.y)) {
    std::swap(first, last);
  }
  const int dx = last.x - first.x;
  const int dy = last.y - first.y;
  if (std::abs(dx) >= 1024 || std::abs(dy) >= 512) {
    return;
  }
  // Both endpoints are included. A zero-length segment still draws a dot.
  const int steps = std::max(std::abs(dx), std::abs(dy));
  const int divisor = std::max(1, steps);
  std::array<int, 3> increments{};
  for (unsigned channel = 0; channel < 3; ++channel) {
    increments[channel] = (last.attributes[channel] - first.attributes[channel]) * 4096 / divisor;
  }
  // Halfway between columns choose the left one. Between rows choose
  // the row in the direction of travel (gpu/lines, slopes 8/80 and 1/8).
  const auto nearest = [divisor](int numerator, bool tie_up) {
    const int shifted = numerator + (divisor - (tie_up ? 0 : 1)) / 2;
    return shifted / divisor - (shifted % divisor < 0 ? 1 : 0);
  };
  const auto look = style();
  const auto draw = span_for(look);
  for (int i = 0; i <= steps; ++i) {
    const int x = wrapped(first.x + nearest(i * dx, false));
    const int y = wrapped(first.y + nearest(i * dy, dy > 0));
    if (visible(x, y)) {
      Attributes values{};
      for (unsigned j = 0; j < 3; ++j) {
        values[j] = (first.attributes[j] + ((increments[j] * i + 2048) >> 12)) * 4096;
      }
      (this->*draw)(look, {}, y, x, x + 1, values, {});
    }
  }
  busy_ = 16 + drawing_time(2 * static_cast<unsigned>(steps));
}

void PsxGpu::polygon() {
  std::array<Vertex, 4> vertices{};
  const bool textured = (command_ & 4) != 0;
  const bool quad = (command_ & 8) != 0;
  const bool gouraud = (command_ & 16) != 0;
  unsigned cursor = 1;
  for (unsigned i = 0; i < (quad ? 4u : 3u); ++i) {
    const auto colour = gouraud && i != 0 ? packet_[cursor++] : packet_[0];
    const auto position = packet_[cursor++];
    const auto uv = textured ? packet_[cursor++] : 0;
    vertices[i] = vertex(position, colour, uv);
    if (textured && i == 0) {
      palette_ = uv >> 16;
    }
    if (textured && i == 1) {
      settings_[kPage] = (settings_[kPage] & ~0x9ffu) | ((uv >> 16) & (high_page_ ? 0x9ffu : 0x1ffu));
    }
  }
  if (textured) {
    load_palette();
  }
  const unsigned setup = gouraud && textured ? 450 : gouraud ? 288 : textured ? 180 : 0;
  busy_ = drawing_time(82 + setup);
  triangle(vertices[0], vertices[1], vertices[2]);
  if (quad) {
    busy_ += drawing_time(46 + setup);
    triangle(vertices[1], vertices[2], vertices[3]);
  }
}

void PsxGpu::triangle(Vertex first, Vertex second, Vertex third) {
  // The colour accumulator starts at the leftmost vertex, the last of them in the packet if two are level. Truncation
  // of the slopes makes this visible even far from an edge (gpu/triangle).
  const Vertex anchor = second.x <= first.x ? (third.x <= second.x ? third : second)
                        : third.x < first.x ? third
                                            : first;
  if (first.y > second.y) {
    std::swap(first, second);
  }
  if (second.y > third.y) {
    std::swap(second, third);
  }
  if (first.y > second.y) {
    std::swap(first, second);
  }
  const auto [left, right] = std::minmax({first.x, second.x, third.x});
  const int dx1 = second.x - first.x;
  const int dx2 = third.x - first.x;
  const int dy1 = second.y - first.y;
  const int dy2 = third.y - first.y;
  const int area = dx1 * dy2 - dx2 * dy1;
  if (area == 0 || right - left >= 1024 || dy2 >= 512) {
    return;
  }

  // Affine attributes advance across a span by a constant 12-bit fraction.
  // Keep the initial products wide for long, thin triangles.
  Attributes horizontal{}, vertical{};
  for (unsigned i = 0; i < 5; ++i) {
    const int delta1 = second.attributes[i] - first.attributes[i];
    const int delta2 = third.attributes[i] - first.attributes[i];
    horizontal[i] = (delta1 * dy2 - delta2 * dy1) * 4096ll / area;
    vertical[i] = (delta2 * dx1 - delta1 * dx2) * 4096ll / area;
  }
  const auto edge = [](const Vertex& start, const Vertex& end, int y) {
    const int height = end.y - start.y;
    const int product = (y - start.y) * (end.x - start.x);
    return start.x + (product + (product > 0 ? height - 1 : 0)) / height;
  };
  const auto look = style();
  const auto from = sampler();
  const auto draw = span_for(look);
  const unsigned rate = (command_ & 20) != 0 ? 4 : reads_back(look) ? 3 : 2; // half ticks a pixel
  unsigned ticks = 0;
  const int clip_left = static_cast<int>(settings_[kTopLeft] & 1023);
  const int clip_right = static_cast<int>(settings_[kBottomRight] & 1023);
  for (int line = first.y; line < third.y; ++line) {
    const int outer = edge(first, third, line);
    const int inner = line < second.y ? edge(first, second, line) : edge(second, third, line);
    // Include the left edge, exclude the right edge and bottom scanline.
    const int start = std::min(inner, outer);
    const int y = wrapped(line);
    const int shift = wrapped(start) - start;
    const int begin = std::max(start + shift, clip_left);
    const int end = std::min(std::max(inner, outer) + shift, clip_right + 1);
    if (begin >= end || !visible(begin, y)) {
      continue;
    }
    Attributes values{};
    for (unsigned i = 0; i < 5; ++i) {
      values[i] = anchor.attributes[i] * 4096 + 2048 + (begin - shift - anchor.x) * horizontal[i] +
                  (line - anchor.y) * vertical[i];
    }
    (this->*draw)(look, from, y, begin, end, values, horizontal);
    ticks += static_cast<unsigned>(end - begin) * rate / 2;
  }
  busy_ += drawing_time(ticks);
}

} // namespace vitrine::devices
