// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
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

std::uint16_t PsxGpu::texture(int u, int v) {
  // E2 replaces selected groups of eight texels, including across page wrap.
  const auto window = settings_[kWindow];
  const auto wrap = [window](unsigned position, unsigned shift) {
    const auto mask = ((window >> shift) & 31) << 3;
    const auto offset = (window >> (shift + 10)) << 3;
    return ((position & ~mask) | (offset & mask)) & 255;
  };
  const unsigned x = wrap(static_cast<unsigned>(u), 0);
  const unsigned y = wrap(static_cast<unsigned>(v), 5);
  const unsigned page = settings_[kPage];
  const unsigned depth = std::min(2u, (page >> 7) & 3);
  const unsigned column = x >> (2 - depth);
  const auto source = address((page & 15) * 64 + column, (page & 16) * 16 + y);

  // Each eight-byte entry spans four halfwords. Direct colour uses eight
  // entries per row, indexed colour four (psx-spx Cache entries).
  const unsigned stride = depth == 2 ? 8 : 4;
  auto& entry = texture_cache_[(y * stride + ((column / 4) & (stride - 1))) & 255];
  if (entry.tag != (source & ~3u)) {
    entry.tag = source & ~3u;
    std::copy_n(vram_.data() + entry.tag, 4, entry.data.data());
  }
  const auto packed = entry.data[source & 3];
  if (depth == 2) {
    return packed;
  }
  const unsigned index = depth == 0 ? (packed >> ((x & 3) * 4)) & 15u : (packed >> ((x & 1) * 8)) & 255u;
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

void PsxGpu::shade(int x, int y, const std::array<int, 5>& attributes) {
  const bool textured = (command_ & 4) != 0 && (command_ >> 5) != kLine;
  const bool raw = textured && (command_ & 1) != 0;
  const unsigned texel = textured ? texture(attributes[3], attributes[4]) : 0;
  if (textured && texel == 0) {
    return; // 8000h is opaque black or a blend source, 0000h is transparent.
  }
  const bool transparent = (command_ & 2) != 0 && (!textured || (texel & 0x8000) != 0);
  const bool shaded = (command_ & 16) != 0 || (textured && !raw);
  const bool dither = (settings_[kPage] & 0x200) != 0 &&
                      ((command_ >> 5) == kLine || ((command_ >> 5) == kPolygon && shaded));
  const unsigned destination = address(static_cast<unsigned>(x), static_cast<unsigned>(y));
  const unsigned back = vram_[destination];
  unsigned colour = texel & 0x8000;
  for (unsigned i = 0; i < 3; ++i) {
    const auto shift = i * 5;
    const int component = static_cast<int>((texel >> shift) & 31);
    int intensity = attributes[i];
    if (textured) {
      intensity = raw ? component * 8 : (component * intensity) >> 4;
    }
    if (dither && !raw) {
      intensity += kDither[y & 3][x & 3];
    }
    int front = std::clamp(intensity >> 3, 0, 31);
    if (transparent) {
      front = blend((settings_[kPage] >> 5) & 3, static_cast<int>((back >> shift) & 31), front);
    }
    colour |= static_cast<unsigned>(front) << shift;
  }
  store(destination, colour);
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
  const auto first = vertex(packet_[1], packet_[0], uv);
  const auto dimensions = packet_[textured ? 3 : 2];
  const int width = size != 0 ? size : static_cast<int>(dimensions & 1023);
  const int height = size != 0 ? size : static_cast<int>((dimensions >> 16) & 511);
  const int dx = !early_ && (settings_[kPage] & 0x1000) != 0 ? -1 : 1;
  const int dy = !early_ && (settings_[kPage] & 0x2000) != 0 ? -1 : 1;
  // A reversed sprite starts at the odd texel of a pair. With U=0,
  // gpu/texture-flip shows texels 1, 0, 255, 254 in that order.
  const int start_u = first.attributes[3] | (dx < 0 ? 1 : 0);
  auto attributes = first.attributes;
  for (int y = 0; y < height; ++y) {
    attributes[4] = first.attributes[4] + y * dy;
    for (int x = 0; x < width; ++x) {
      if (visible(first.x + x, first.y + y)) {
        attributes[3] = start_u + x * dx;
        shade(first.x + x, first.y + y, attributes);
      }
    }
  }
  busy_ = 16 + static_cast<unsigned>(width * height);
}

void PsxGpu::line() {
  const bool gouraud = (command_ & 16) != 0;
  auto first = vertex(packet_[1], packet_[0], 0);
  auto last = vertex(packet_[gouraud ? 3 : 2], packet_[gouraud ? 2 : 0], 0);
  if (first.x > last.x) {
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
  auto attributes = first.attributes;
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
  for (int i = 0; i <= steps; ++i) {
    const int x = first.x + nearest(i * dx, false);
    const int y = first.y + nearest(i * dy, dy > 0);
    if (visible(x, y)) {
      for (unsigned j = 0; j < 3; ++j) {
        attributes[j] = first.attributes[j] + ((increments[j] * i + 2048) >> 12);
      }
      shade(x, y, attributes);
    }
  }
  busy_ = 16 + static_cast<unsigned>(steps);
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
  busy_ = 32;
  triangle(vertices[0], vertices[1], vertices[2]);
  if (quad) {
    triangle(vertices[1], vertices[2], vertices[3]);
  }
}

void PsxGpu::triangle(Vertex first, Vertex second, Vertex third) {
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
  // The colour accumulator starts at the leftmost vertex. Truncation of
  // the slopes makes this visible even far from an edge (gpu/triangle).
  const Vertex& anchor = first.x == left ? first : second.x == left ? second : third;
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
  std::array<std::int64_t, 5> horizontal{}, vertical{};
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
  for (int y = first.y; y < third.y; ++y) {
    const int outer = edge(first, third, y);
    const int inner = y < second.y ? edge(first, second, y) : edge(second, third, y);
    // Include the left edge, exclude the right edge and bottom scanline.
    const int begin = std::max(std::min(inner, outer), static_cast<int>(settings_[kTopLeft] & 1023));
    const int end = std::min(std::max(inner, outer), static_cast<int>(settings_[kBottomRight] & 1023) + 1);
    if (begin >= end || !visible(begin, y)) {
      continue;
    }
    std::array<std::int64_t, 5> values{};
    for (unsigned i = 0; i < 5; ++i) {
      values[i] = anchor.attributes[i] * 4096 + 2048 + (begin - anchor.x) * horizontal[i] + (y - anchor.y) * vertical[i];
    }
    for (int x = begin; x < end; ++x) {
      std::array<int, 5> attributes{};
      for (unsigned i = 0; i < 5; ++i) {
        attributes[i] = static_cast<int>(values[i] >> 12);
        values[i] += horizontal[i];
      }
      shade(x, y, attributes);
    }
    busy_ += static_cast<unsigned>(end - begin);
  }
}

} // namespace vitrine::devices
