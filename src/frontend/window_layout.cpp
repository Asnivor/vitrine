// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/window_layout.h"

#include <algorithm>

namespace vitrine::frontend {

namespace {

struct Box {
  float x, y, w, h;
  [[nodiscard]] bool overlaps(const Box& o, float gap) const {
    return x < o.x + o.w + gap && o.x < x + w + gap && y < o.y + o.h + gap && o.y < y + h + gap;
  }
};

// A fraction (of the room the window has to move in) back to a top-left corner, kept inside.
float from_fraction(float fraction, float size, float lo, float hi) {
  const float room = std::max(0.0f, hi - lo - size);
  return lo + std::clamp(fraction, 0.0f, 1.0f) * room;
}

} // namespace

std::pair<float, float> to_fraction(const WindowPlace& place, float width, float height, const WindowArea& area) {
  const float room_x = std::max(1.0f, area.right - area.left - width);
  const float room_y = std::max(1.0f, area.bottom - area.top - height);
  return {std::clamp((place.x - area.left) / room_x, 0.0f, 1.0f), std::clamp((place.y - area.top) / room_y, 0.0f, 1.0f)};
}

std::vector<WindowPlace> stack_windows(const std::vector<FloatingWindow>& windows, const WindowArea& area, float gap,
                                       const std::vector<WindowRect>& obstacles) {
  std::vector<WindowPlace> out(windows.size());
  std::vector<Box> taken;
  for (const auto& o : obstacles) {
    taken.push_back({o.x, o.y, o.w, o.h});
  }
  // the dragged ones first: they stay put (inside the area)
  for (std::size_t i = 0; i < windows.size(); ++i) {
    const auto& w = windows[i];
    if (w.pinned_x && w.pinned_y) {
      out[i] = {from_fraction(*w.pinned_x, w.width, area.left, area.right),
                from_fraction(*w.pinned_y, w.height, area.top, area.bottom)};
      taken.push_back({out[i].x, out[i].y, w.width, w.height});
    }
  }
  // the rest in columns from the top right
  float column_right = area.right - gap;
  float column_width = 0;
  float y = area.top + gap;
  for (std::size_t i = 0; i < windows.size(); ++i) {
    const auto& w = windows[i];
    if (w.pinned_x && w.pinned_y) {
      continue;
    }
    for (int tries = 0; tries < 64; ++tries) {
      // full: a new column to the left of this one (but never off the area: then it just overlaps)
      if (y + w.height > area.bottom - gap && y > area.top + gap) {
        const float next = column_right - column_width - gap;
        if (next - w.width >= area.left) {
          column_right = next;
          column_width = 0;
          y = area.top + gap;
        }
      }
      const Box here{column_right - w.width, y, w.width, w.height};
      const auto clash = std::ranges::find_if(taken, [&](const Box& t) { return here.overlaps(t, 0); });
      if (clash == taken.end()) {
        break;
      }
      y = clash->y + clash->h + gap;  // below what is in the way
    }
    out[i] = {std::max(area.left, column_right - w.width), y};
    taken.push_back({out[i].x, out[i].y, w.width, w.height});
    column_width = std::max(column_width, w.width);
    y += w.height + gap;
  }
  return out;
}

} // namespace vitrine::frontend
